#pragma once
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "mbedtls/sha256.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"

static httpd_handle_t update_server;
static TaskHandle_t update_stop_worker;
static const esp_partition_t *candidate;
static char upload_pin[12], digest[65], version_text[33];
static atomic_int upload_state;
static atomic_uint upload_percent;
static atomic_bool closing;
// Both upload paths write to the same inactive application partition.
static atomic_bool ota_partition_busy;
enum { WAIT_FILE, RECEIVING, STAGED, START_FAILED, FAILED, STOPPING, CLOSED };
static int64_t deadline;
static lv_obj_t *update_box, *update_info, *install_btn, *close_btn, *progress_text;

static void format_update_version(char label[33], const char *version)
{
    unsigned sequence;
    char extra;
    if (sscanf(version, "smartway-%u%c", &sequence, &extra) == 1 && sequence >= 52)
        snprintf(label, 33, "v1.0.%u", sequence - 1);
    else
        snprintf(label, 33, "%.32s", version);
}

static esp_err_t upload_page(httpd_req_t *r)
{
    return httpd_resp_sendstr(r,
        "<meta name=viewport content='width=device-width'><h2>Portworld firmware</h2>"
        "<p>Select an application .bin only. Verify its SHA-256 on the panel.</p>"
        "<input type=file id=file accept=.bin><input placeholder='Panel code' id=pin>"
        "<button onclick='sendFile()'>Stage update</button><p id=msg></p>"
        "<script>async function sendFile(){let f=document.getElementById('file').files[0];"
        "if(!f)return;msg.textContent='Uploading...';try{let res=await fetch('/image',"
        "{method:'POST',headers:{'X-Panel-Code':pin.value},body:f});"
        "msg.textContent=await res.text()}catch(e){msg.textContent='Connection lost'}}</script>");
}

static esp_err_t upload_image(httpd_req_t *r)
{
    char code[12];
    if (httpd_req_get_hdr_value_str(r,"X-Panel-Code",code,sizeof(code))!=ESP_OK ||
        strcmp(code,upload_pin) || atomic_load(&closing) || atomic_load(&upload_state)!=WAIT_FILE ||
        esp_timer_get_time()>deadline || r->content_len<512 || r->content_len>candidate->size)
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Check code, file size and upload window");
    const size_t buffer_size=2048;
    // The Gen 1 board has PSRAM. Keep the receive buffer off the HTTP task's
    // internal stack, while esp_ota_write handles its own flash staging.
    unsigned char *buf=heap_caps_malloc(buffer_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!buf) {
        atomic_store(&upload_state,FAILED);
        return httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"No memory for the upload buffer");
    }
    atomic_store(&upload_state,RECEIVING);
    esp_ota_handle_t handle=0;
    esp_err_t err=esp_ota_begin(candidate,r->content_len,&handle);
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    if (mbedtls_sha256_starts(&sha,0)) err=ESP_FAIL;
    unsigned char hash[32];
    size_t left=r->content_len;
    while (left && err==ESP_OK) {
        int n=httpd_req_recv(r,(char *)buf,left<buffer_size?left:buffer_size);
        if (n<=0 || atomic_load(&closing) || esp_timer_get_time()>deadline || mbedtls_sha256_update(&sha,buf,n)) {
            err=ESP_FAIL;
            break;
        }
        err=esp_ota_write(handle,buf,n);
        left-=n;
        if (err==ESP_OK) atomic_store(&upload_percent,
            (unsigned)((r->content_len-left)*100ULL/r->content_len));
    }
    free(buf);
    if (mbedtls_sha256_finish(&sha,hash)) err=ESP_FAIL;
    mbedtls_sha256_free(&sha);
    if (err==ESP_OK) err=esp_ota_end(handle);
    else if (handle) esp_ota_abort(handle);
    esp_app_desc_t desc;
    if (err==ESP_OK) err=esp_ota_get_partition_description(candidate,&desc);
    if (err!=ESP_OK || memcmp(desc.project_name,esp_app_get_description()->project_name,sizeof(desc.project_name))) {
        atomic_store(&upload_state,FAILED);
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Upload failed or wrong application");
    }
    for (int i=0;i<32;i++) snprintf(digest+2*i,3,"%02x",hash[i]);
    memcpy(version_text,desc.version,32);
    atomic_store(&upload_state,STAGED);
    return httpd_resp_sendstr(r,"Staged. Compare SHA-256 with your trusted local file on the touchscreen.");
}

static void update_stop_task(void *unused)
{
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    while (update_server && httpd_stop(update_server)!=ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    update_server=NULL;
    update_stop_worker=NULL;
    atomic_store(&upload_state,CLOSED);
    atomic_store(&ota_partition_busy,false);
    vTaskDelete(NULL);
}

static void update_close(lv_event_t *e)
{
    if (atomic_exchange(&closing,true)) return;
    if (update_stop_worker) {
        atomic_store(&upload_state,STOPPING);
        xTaskNotifyGive(update_stop_worker);
    } else {
        atomic_store(&upload_state,CLOSED);
        atomic_store(&ota_partition_busy,false);
    }
}

static void update_install(lv_event_t *e)
{
    if (atomic_load(&upload_state)!=STAGED || esp_timer_get_time()>deadline) return;
    if (esp_ota_set_boot_partition(candidate)==ESP_OK) esp_restart();
    atomic_store(&upload_state,FAILED);
}

static void update_tick(lv_timer_t *timer)
{
    int state=atomic_load(&upload_state);
    if (atomic_load(&closing)) {
        lv_timer_del(timer);
        lv_obj_del(update_box);
        dashboard_return_home();
        return;
    }
    if (esp_timer_get_time()>deadline) { update_close(NULL); return; }
    if (state==RECEIVING) {
        char progress[24];
        snprintf(progress,sizeof(progress),"Updating %u%%",atomic_load(&upload_percent));
        lv_obj_add_flag(update_info,LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(close_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(install_btn,LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(progress_text,LV_OBJ_FLAG_HIDDEN);
        if (strcmp(lv_label_get_text(progress_text),progress))
            lv_label_set_text(progress_text,progress);
        return;
    }
    lv_obj_add_flag(progress_text,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(update_info,LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(close_btn,LV_OBJ_FLAG_HIDDEN);
    if (state==FAILED) {
        lv_obj_add_flag(install_btn,LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(update_info,"Update failed. Close and try again.");
    }
    if (state==STAGED) {
        char label[33];
        format_update_version(label, version_text);
        lv_label_set_text_fmt(update_info,"Version %.32s\n\nCompare this SHA-256 with your local file.\n\n%.16s\n%.16s\n%.16s\n%.16s\n\nInstall only if all digits match.",
            label,digest,digest+16,digest+32,digest+48);
        lv_obj_clear_flag(install_btn,LV_OBJ_FLAG_HIDDEN);
    }
}

static void update_open(lv_event_t *e)
{
    if (atomic_exchange(&ota_partition_busy,true)) return;
    update_box=panel_box();
    lv_obj_t *installed_version = lv_label_create(update_box);
    char label[33];
    format_update_version(label, esp_app_get_description()->version);
    lv_label_set_text_fmt(installed_version, "Installed firmware: %s", label);
    lv_obj_set_width(installed_version, 424);
    lv_obj_set_pos(installed_version, 28, 14);
    update_info=lv_label_create(update_box);
    lv_obj_set_width(update_info,424);
    lv_obj_set_pos(update_info,28,42);
    close_btn=lv_obj_get_parent(panel_action(update_box,22,399,"Back",update_close));
    install_btn=lv_obj_get_parent(panel_action(update_box,258,399,"Install and restart",update_install));
    lv_obj_add_flag(install_btn,LV_OBJ_FLAG_HIDDEN);
    progress_text=lv_label_create(update_box);
    lv_obj_set_style_text_font(progress_text,&lv_font_montserrat_32,0);
    lv_obj_center(progress_text);
    lv_obj_add_flag(progress_text,LV_OBJ_FLAG_HIDDEN);
    atomic_store(&closing,false);
    atomic_store(&upload_percent,0);
    deadline=esp_timer_get_time()+300000000LL;
    atomic_store(&upload_state,WAIT_FILE);
    lv_timer_create(update_tick,250,NULL);
    char address[16];
    candidate=esp_ota_get_next_update_partition(NULL);
    if (!panel_network_ip(address,sizeof(address)) || !candidate) {
        lv_label_set_text(update_info,"Check the network and OTA partitions.");
        return;
    }
    // Reserve the shutdown task before opening the server while memory is available.
    if (xTaskCreate(update_stop_task,"stop_ota",4096,NULL,4,&update_stop_worker)!=pdPASS) {
        update_stop_worker=NULL;
        lv_label_set_text(update_info,"Not enough memory to start local firmware upload.");
        return;
    }
    snprintf(upload_pin,sizeof(upload_pin),"%08u",(unsigned)(esp_random()%100000000));
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();
    config.stack_size=5120;
    config.recv_wait_timeout=5;
    config.lru_purge_enable=true;
    httpd_uri_t page={.uri="/",.method=HTTP_GET,.handler=upload_page};
    httpd_uri_t upload={.uri="/image",.method=HTTP_POST,.handler=upload_image};
    // Use a separate control socket for each attempt as well as a separate HTTP port.
    config.server_port=8080;
    config.ctrl_port=32769;
    esp_err_t err=httpd_start(&update_server,&config);
    if (err!=ESP_OK) {
        config.server_port=8081;
        config.ctrl_port=32770;
        err=httpd_start(&update_server,&config);
    }
    const char *phase="start";
    if (err==ESP_OK) {
        phase="register page";
        err=httpd_register_uri_handler(update_server,&page);
    }
    if (err==ESP_OK) {
        phase="register upload";
        err=httpd_register_uri_handler(update_server,&upload);
    }
    if (err!=ESP_OK) {
        ESP_LOGE("smartway","Local OTA %s: %s. Largest internal block: %u",
                 phase,esp_err_to_name(err),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
        atomic_store(&upload_state,START_FAILED);
        lv_label_set_text_fmt(update_info,"Could not start firmware upload\n\n%s: %s\n\nClose and try again.",
                              phase,esp_err_to_name(err));
        return;
    }
    lv_label_set_text_fmt(update_info,"Local firmware update\n\nTrusted LAN only. Open within 5 minutes\n\nhttp://%s:%u/\n\nPanel code   %s\n\nUpload the application .bin only.",
                          address,(unsigned)config.server_port,upload_pin);
}

static lv_timer_t *trial_timer;
static int64_t trial_healthy_since;

static void trial_timeout(lv_timer_t *timer)
{
    ESP_LOGE("smartway", "OTA trial timed out without stable Home Assistant communication; rolling back");
    if (esp_ota_mark_app_invalid_rollback_and_reboot()!=ESP_OK) esp_restart();
}

static void update_trial_begin(void)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)!=ESP_OK ||
        state!=ESP_OTA_IMG_PENDING_VERIFY) return;
    ESP_LOGI("smartway", "OTA trial boot: %.32s", esp_app_get_description()->version);
    trial_timer=lv_timer_create(trial_timeout,90000,NULL);
    if (!trial_timer) trial_timeout(NULL);
}

static void update_trial_check(bool healthy)
{
    if (!trial_timer) return;
    if (!healthy) {
        trial_healthy_since=0;
        return;
    }
    int64_t now=esp_timer_get_time();
    if (!trial_healthy_since) trial_healthy_since=now;
    if (now-trial_healthy_since>=5000000 &&
        esp_ota_mark_app_valid_cancel_rollback()==ESP_OK) {
        ESP_LOGI("smartway", "OTA trial confirmed: %.32s", esp_app_get_description()->version);
        lv_timer_del(trial_timer);
        trial_timer=NULL;
    }
}
