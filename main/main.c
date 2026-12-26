#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "wifi.h"
#include "ota.h"
#include "easy_arduino.h"

#define WIFI_SSID    "Repeater-0A88"
#define WIFI_PASS    "harmonis123"
#define ESP_DOMAIN   "esp32"          /* Bisa diakses via http://esp32.local */

static const char *TAG = "main";

static void on_ota_event(const ota_evt_t *evt, void *user_data)
{
    (void)user_data;
    switch (evt->id) {
    case OTA_EVT_START:
        ESP_LOGI(TAG, "OTA dimulai (total %u byte)", (unsigned)evt->total_bytes);
        break;
    case OTA_EVT_PROGRESS:
        if (evt->total_bytes > 0) {
            int pct = (int)((evt->bytes_written * 100U) / evt->total_bytes);
            ESP_LOGI(TAG, "OTA progres: %d%% (%u/%u byte)",
                     pct, (unsigned)evt->bytes_written, (unsigned)evt->total_bytes);
        }
        break;
    case OTA_EVT_SUCCESS:
        ESP_LOGI(TAG, "OTA sukses! Perangkat akan reboot...");
        break;
    case OTA_EVT_FAILED:
        ESP_LOGE(TAG, "OTA gagal: %s", esp_err_to_name(evt->err));
        break;
    }
}

void ota(void *pvParameters)
{
    ota_app_info_t info;
    if (ota_get_running_info(&info) == ESP_OK) {
        ESP_LOGI(TAG, "Firmware: %s v%s | Partisi: %s",
                 info.project_name, info.version, info.partition_label);
    }

    /* 1. Hubungkan Wi-Fi terlebih dahulu */
    ESP_ERROR_CHECK(wifi_init());
    wifi_set_tx_power(11);
    wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW20);
    wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW20);
    ESP_LOGI(TAG, "Menghubungkan ke Wi-Fi %s...", WIFI_SSID);

    if (wifi_connect(WIFI_SSID, WIFI_PASS, 30000) == ESP_OK) {
        char ip[WIFI_IP_STR_LEN];
        wifi_get_ip(ip, sizeof(ip));
        ESP_LOGI(TAG, "Wi-Fi terhubung! IP: %s", ip);
    } else {
        /* Hentikan retry STA agar tidak mengganggu radio SoftAP */
        wifi_disconnect();
        ESP_LOGW(TAG, "Wi-Fi gagal, mengaktifkan SoftAP ESP32-OTA...");
        ESP_ERROR_CHECK(wifi_start_ap("ESP32-OTA", "12345678"));
    }

    /* 2. Jalankan OTA Server + Domain lokal + Web Serial Monitor */
    ota_enable_web_serial(false);
    ota_server_cfg_t ota_cfg = OTA_SERVER_CONFIG_DEFAULT(ESP_DOMAIN);
    ota_cfg.event_cb = on_ota_event;

    ota_handle_t ota_srv = NULL;
    ESP_ERROR_CHECK(ota_server_start(&ota_cfg, &ota_srv));

    /* Tandai firmware valid jika baru saja boot dari partisi OTA */
    ota_mark_valid();

    ESP_LOGI(TAG, "Siap OTA! Buka http://%s.local/ atau kirim:", ESP_DOMAIN);
    ESP_LOGI(TAG, "  curl -X POST --data-binary @build/MyEasyLibrary.bin http://%s.local/ota",
             ESP_DOMAIN);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

void blink(void *pvParameters)
{
    pinMode(15, OUTPUT);

    while (1) {
        digitalWrite(15, HIGH);
        ESP_LOGI(TAG, "LED ON");
        vTaskDelay(pdMS_TO_TICKS(500));
        digitalWrite(15, LOW);
        ESP_LOGI(TAG, "LED OFF");
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void app_main(void)
{
    xTaskCreate(blink, "blink", 1024, NULL, 1, NULL);
    xTaskCreate(ota, "ota", 4096, NULL, 5, NULL);
}