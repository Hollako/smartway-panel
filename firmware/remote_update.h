#pragma once
#include "esp_http_client.h"
#include "mbedtls/base64.h"
#include "mbedtls/pk.h"
#include "ota_public_key.h"

enum remote_ota_state {REMOTE_IDLE, REMOTE_DOWNLOADING, REMOTE_REBOOTING, REMOTE_FAILED};
static atomic_int remote_ota_state;
static atomic_uint remote_ota_percent;
static atomic_uint remote_ota_sequence;
static atomic_int remote_ota_error;
static lv_obj_t *remote_ota_box, *remote_ota_label;
static int64_t remote_ota_failed_at;

typedef struct {
    unsigned sequence, port;
    size_t size;
    char sha256[65];
    char download_key[33];
} remote_release;
static QueueHandle_t remote_update_requests;

static void digest_text(const unsigned char digest[32], char output[65])
{
    for (unsigned i=0; i<32; i++) snprintf(output + i*2, 3, "%02x", digest[i]);
}

static unsigned firmware_sequence(void)
{
    const char *version = esp_app_get_description()->version;
    unsigned sequence;
    char extra;
    return sscanf(version, "smartway-%u%c", &sequence, &extra) == 1 ? sequence : 0;
}

static bool release_signature_valid(const remote_release *release, const char *signature)
{
    if (!signature || strlen(signature) > 112) return false;
    unsigned char decoded[80], digest[32];
    size_t length;
    if (mbedtls_base64_decode(decoded, sizeof(decoded), &length,
                              (const unsigned char *)signature, strlen(signature))) return false;
    char payload[160];
    int size = snprintf(payload, sizeof(payload), "smartway_sm43p_g1\n%u\n%zu\n%s\n",
                        release->sequence, release->size, release->sha256);
    if (size < 0 || size >= sizeof(payload) ||
        mbedtls_sha256((const unsigned char *)payload, size, digest, 0)) return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int err = mbedtls_pk_parse_public_key(&key, (const unsigned char *)ota_public_key,
                                         sizeof(ota_public_key));
    if (!err) err = mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), decoded, length);
    mbedtls_pk_free(&key);
    return err == 0;
}

static esp_err_t download_release(const remote_release *release, void (*flush_progress)(void),
                                  bool *retryable)
{
    *retryable = false;
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (!target || release->size > target->size) return ESP_ERR_INVALID_SIZE;
    char url[260];
    int length = snprintf(url, sizeof(url), "http://%s:%u/api/smartway_esp32_panel/firmware/%s",
                          cfg_data.ha, release->port, release->sha256);
    if (length < 0 || length >= sizeof(url)) return ESP_ERR_INVALID_SIZE;
    esp_http_client_config_t config = {
        .url = url, .timeout_ms = 7000, .disable_auto_redirect = true,
        .buffer_size = 1024, .buffer_size_tx = 512,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return ESP_ERR_NO_MEM;
    esp_err_t err = esp_http_client_set_header(client, "X-SmartWay-Download", release->download_key);
    if (err == ESP_OK) {
        err = esp_http_client_open(client, 0);
        if (err != ESP_OK) *retryable = true;
    }
    esp_ota_handle_t handle = 0;
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    const size_t buffer_size = 4096;
    unsigned char *buffer = heap_caps_malloc(buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buffer && err == ESP_OK) err = ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        int64_t content_size = esp_http_client_fetch_headers(client);
        int status = esp_http_client_get_status_code(client);
        if (status != 200 || content_size != release->size) {
            *retryable = content_size < 0 || (status >= 500 && status < 600);
            err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    if (err == ESP_OK) err = esp_ota_begin(target, release->size, &handle);
    if (err == ESP_OK && mbedtls_sha256_starts(&sha, 0)) err = ESP_FAIL;

    size_t written = 0;
    while (err == ESP_OK && written < release->size) {
        size_t left = release->size - written;
        int received = esp_http_client_read(client, (char *)buffer,
                                            left < buffer_size ? left : buffer_size);
        if (received <= 0) {
            *retryable = true;
            err = ESP_ERR_HTTP_INCOMPLETE_DATA;
            break;
        }
        if (mbedtls_sha256_update(&sha, buffer, received)) {
            err = ESP_FAIL;
            break;
        }
        err = esp_ota_write(handle, buffer, received);
        if (err != ESP_OK) break;
        written += received;
        atomic_store(&remote_ota_percent, (unsigned)(written * 99ULL / release->size));
        flush_progress();
    }
    unsigned char digest[32];
    free(buffer);
    if (err == ESP_OK && mbedtls_sha256_finish(&sha, digest)) err = ESP_FAIL;
    mbedtls_sha256_free(&sha);
    esp_http_client_cleanup(client);
    if (err == ESP_OK) {
        char computed[65];
        digest_text(digest, computed);
        if (strcmp(computed, release->sha256)) err = ESP_ERR_INVALID_CRC;
    }
    if (err != ESP_OK) {
        if (handle) esp_ota_abort(handle);
        return err;
    }
    err = esp_ota_end(handle);
    esp_app_desc_t candidate_desc;
    if (err == ESP_OK) err = esp_ota_get_partition_description(target, &candidate_desc);
    if (err != ESP_OK) return err;

    char expected_version[32];
    snprintf(expected_version, sizeof(expected_version), "smartway-%u", release->sequence);
    if (strncmp(candidate_desc.project_name, "smartway_sm43p_g1", sizeof(candidate_desc.project_name)) ||
        strncmp(candidate_desc.version, expected_version, sizeof(candidate_desc.version)))
        return ESP_ERR_INVALID_VERSION;
    return esp_ota_set_boot_partition(target);
}

static void remote_update_run(const remote_release *release, void (*flush_progress)(void))
{
    bool retryable;
    esp_err_t err = download_release(release, flush_progress, &retryable);
    if (err != ESP_OK && retryable) {
        ESP_LOGW("smartway", "Retrying interrupted HA OTA: %s", esp_err_to_name(err));
        atomic_store(&remote_ota_percent, 0);
        flush_progress();
        vTaskDelay(pdMS_TO_TICKS(1000));
        err = download_release(release, flush_progress, &retryable);
    }
    if (err == ESP_OK) {
        atomic_store(&remote_ota_percent, 100);
        atomic_store(&remote_ota_state, REMOTE_REBOOTING);
        for (unsigned i = 0; i < 6; i++) {
            vTaskDelay(pdMS_TO_TICKS(100));
            flush_progress();
        }
        esp_restart();
    }
    ESP_LOGE("smartway", "HA OTA failed: %s", esp_err_to_name(err));
    atomic_store(&remote_ota_error, err);
    atomic_store(&remote_ota_state, REMOTE_FAILED);
}

static bool ota_number(const cJSON *object, const char *key, unsigned min, unsigned max,
                       unsigned *result)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(item) || item->valuedouble < min || item->valuedouble > max ||
        item->valuedouble != item->valueint) return false;
    *result = item->valueint;
    return true;
}

static void remote_update_offer(const char *data, size_t size)
{
    if (atomic_load(&remote_ota_state) != REMOTE_IDLE || !cfg_data.ha[0] ||
        atomic_load(&ota_partition_busy) || size > 512) return;
    esp_ota_img_states_t running_state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &running_state) == ESP_OK &&
        running_state == ESP_OTA_IMG_PENDING_VERIFY) return;
    cJSON *json = cJSON_ParseWithLength(data, size);
    if (!json) return;
    unsigned length;
    remote_release release;
    const char *hash = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "sha256"));
    const char *signature = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "signature"));
    const char *download_key = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "download_key"));
    if (!ota_number(json, "sequence", 1, INT32_MAX, &release.sequence) ||
        release.sequence <= firmware_sequence() ||
        !ota_number(json, "size", 512, 0x500000, &length) ||
        !ota_number(json, "port", 1, 65535, &release.port) ||
        !hash || strlen(hash) != 64 || strspn(hash, "0123456789abcdef") != 64 ||
        !download_key || strlen(download_key) != 32 ||
        strspn(download_key, "0123456789abcdef") != 32) {
        cJSON_Delete(json);
        return;
    }
    release.size = length;
    memcpy(release.sha256, hash, sizeof(release.sha256));
    memcpy(release.download_key, download_key, sizeof(release.download_key));
    bool allowed = release_signature_valid(&release, signature);
    cJSON_Delete(json);
    if (!allowed) return;
    if (atomic_exchange(&ota_partition_busy,true)) return;
    atomic_store(&remote_ota_sequence, release.sequence);
    atomic_store(&remote_ota_percent, 0);
    atomic_store(&remote_ota_error, ESP_OK);
    atomic_store(&remote_ota_state, REMOTE_DOWNLOADING);
    if (xQueueSend(remote_update_requests, &release, 0) != pdPASS) {
        atomic_store(&remote_ota_error, ESP_ERR_INVALID_STATE);
        ESP_LOGE("smartway", "Could not queue HA OTA request");
        atomic_store(&remote_ota_state, REMOTE_FAILED);
    }
}

// Only the LVGL timer updates the overlay.
static void remote_update_tick(void)
{
    int state = atomic_load(&remote_ota_state);
    if (state == REMOTE_IDLE) return;
    if (!remote_ota_box) {
        remote_ota_box = panel_box();
        remote_ota_label = lv_label_create(remote_ota_box);
        lv_obj_set_style_text_font(remote_ota_label, &lv_font_montserrat_32, 0);
        lv_obj_center(remote_ota_label);
    }
    char text[32];
    if (state == REMOTE_FAILED) {
        snprintf(text, sizeof(text), "Update failed");
        if (!remote_ota_failed_at) remote_ota_failed_at = esp_timer_get_time();
        if (esp_timer_get_time() - remote_ota_failed_at > 4000000) {
            lv_obj_del(remote_ota_box);
            remote_ota_box = NULL;
            remote_ota_failed_at = 0;
            atomic_store(&ota_partition_busy,false);
            atomic_store(&remote_ota_state, REMOTE_IDLE);
            return;
        }
    } else {
        unsigned percent = atomic_load(&remote_ota_percent);
        snprintf(text, sizeof(text), "Updating %u%%", percent);
    }
    if (strcmp(lv_label_get_text(remote_ota_label), text))
        lv_label_set_text(remote_ota_label, text);
}
