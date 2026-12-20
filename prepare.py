from pathlib import Path
import subprocess, shutil, argparse

root = Path(__file__).resolve().parent
vendor = root / "vendor/gen1"
revision = "d0348b59e977b9518322c26294f5607b53dba442"
parser = argparse.ArgumentParser(description="Prepare a clean build tree without modifying the SDK")
parser.add_argument("mode", choices=["demo", "entrance"])
parser.add_argument("destination", type=Path)
args = parser.parse_args()
dst = args.destination.resolve()
if dst.exists() or " " in str(dst):
    parser.error("Use a new directory with no spaces in the full path")
subprocess.run(["git", "clone", "--no-hardlinks", str(vendor), str(dst)], check=True)
subprocess.run(["git", "-C", str(dst), "checkout", "--detach", revision], check=True)
from gen1_compat import apply, apply_panel_runtime, apply_panel_network_start
apply(dst)
with (dst / "sdkconfig.defaults").open("a") as out:
    out.write("\n# CONFIG_APP_FEATURE_MQTT is not set\n")
if args.mode == "entrance":
    apply_panel_runtime(dst)
    project = dst / "CMakeLists.txt"
    text = project.read_text(encoding="utf8")
    assert text.count("project(lvgl_customer_sdk)") == 1
    project.write_text(text.replace("project(lvgl_customer_sdk)", "project(smartway_sm43p_g1)"), encoding="utf8")
    main = dst / "main/main.c"
    code = main.read_text(encoding="utf8")
    assert code.count("    app_ui_start();") == 1
    wifi_start = "    ESP_ERROR_CHECK(wifi_management_start());"
    assert code.count(wifi_start) == 1
    hardware_tick = "    ESP_ERROR_CHECK(lvgl_rt_start_hw_tick_1ms());"
    assert code.count(hardware_tick) == 1
    code = code.replace("    app_ui_start();", "    app_ui_start();\n    panel_start();")
    code = code.replace(hardware_tick, "    /* The LVGL port already provides the 1 ms tick. */")
    # Wi-Fi reserves internal DMA buffers before MQTT allocates its receive buffer and task.
    code = code.replace(wifi_start, wifi_start + "\n    panel_start_mqtt();")
    main.write_text('#include "panel.h"\n' + code, encoding="utf8")
    apply_panel_network_start(dst)
    with (dst / "sdkconfig.defaults").open("a") as out:
        out.write(
            "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y\n"
            "CONFIG_HTTPD_MAX_REQ_HDR_LEN=2048\n"
            "# Keep the RGB framebuffer accessible while OTA writes flash.\n"
            "CONFIG_SPIRAM_XIP_FROM_PSRAM=y\n"
        )
    cmake = main.parent / "CMakeLists.txt"
    widget_fonts = sorted((root / "firmware/fonts").glob("widget_bold_*.c"))
    for font in widget_fonts:
        shutil.copy(font, main.parent / "fonts")
    sources = "\n".join(f"        fonts/{font.name}" for font in widget_fonts)
    cmake.write_text(cmake.read_text(encoding="utf8").replace("set(MAIN_REQUIRES",
        "set(MAIN_REQUIRES esp_http_server esp_http_client app_update mbedtls esp_app_format esp_partition json")
        .replace("set(MAIN_SRCS", f"set(MAIN_SRCS\n{sources}"), encoding="utf8")
    for header in ("panel.h", "setup.h", "setup_input.h", "update.h", "dashboard.h",
                   "remote_update.h", "ota_public_key.h", "portworld_widget_style.h",
                   "panel_display.h"):
        shutil.copy(root / "firmware" / header, main.parent)
    subprocess.run(["pwsh", "-NoProfile", "-File", str(root / "encode-logo.ps1"),
                    "-Destination", str(main.parent / "smartway_pixels.h")], check=True)
