/*
    Ini semua hanya contoh kode untuk ESP32 menggunakan FreeRTOS dan Arduino framework.
*/

#include <stdio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "esp_log.h"
#include "wifi.h"
#include "easy_arduino.h"

#define MAX_SCAN_AP 20
#define LED_BUILTIN 15
#define BUZZER_PIN  10

/* Definisi frekuensi nada (Hz) */
#define REST      0
#define NOTE_G3   196
#define NOTE_GS3  208
#define NOTE_A3   220
#define NOTE_AS3  233
#define NOTE_B3   247
#define NOTE_C4   262
#define NOTE_CS4  277
#define NOTE_D4   294
#define NOTE_DS4  311
#define NOTE_E4   330
#define NOTE_F4   349
#define NOTE_FS4  370
#define NOTE_G4   392
#define NOTE_GS4  415
#define NOTE_A4   440
#define NOTE_AS4  466
#define NOTE_B4   494
#define NOTE_C5   523
#define NOTE_CS5  554
#define NOTE_D5   587
#define NOTE_DS5  622
#define NOTE_E5   659
#define NOTE_F5   698
#define NOTE_FS5  740
#define NOTE_G5   784
#define NOTE_GS5  831
#define NOTE_A5   880
#define NOTE_AS5  932
#define NOTE_B5   988
#define NOTE_C6   1047

static const char *TAG = "main";

/* Pasangan {nada, pembagi_durasi}: positif = not biasa, negatif = not bertitik (dotted) */
typedef struct {
    uint16_t note;
    int8_t divider;
} mario_note_t;

/* Super Mario Bros. Overworld Theme (versi panjang: Intro + Bagian A + Bagian B + Bagian C) */
static const mario_note_t MARIO_MELODY[] = {
    /* Intro */
    {NOTE_E5, 8}, {NOTE_E5, 8}, {REST, 8}, {NOTE_E5, 8}, {REST, 8}, {NOTE_C5, 8}, {NOTE_E5, 4},
    {NOTE_G5, 4}, {REST, 4}, {NOTE_G4, 4}, {REST, 4},

    /* Bagian A (ulang 1) */
    {NOTE_C5, -4}, {NOTE_G4, 8}, {REST, 4}, {NOTE_E4, -4},
    {NOTE_A4, 4}, {NOTE_B4, 4}, {NOTE_AS4, 8}, {NOTE_A4, 4},
    {NOTE_G4, -8}, {NOTE_E5, -8}, {NOTE_G5, -8}, {NOTE_A5, 4}, {NOTE_F5, 8}, {NOTE_G5, 8},
    {REST, 8}, {NOTE_E5, 4}, {NOTE_C5, 8}, {NOTE_D5, 8}, {NOTE_B4, -4},

    /* Bagian A (ulang 2) */
    {NOTE_C5, -4}, {NOTE_G4, 8}, {REST, 4}, {NOTE_E4, -4},
    {NOTE_A4, 4}, {NOTE_B4, 4}, {NOTE_AS4, 8}, {NOTE_A4, 4},
    {NOTE_G4, -8}, {NOTE_E5, -8}, {NOTE_G5, -8}, {NOTE_A5, 4}, {NOTE_F5, 8}, {NOTE_G5, 8},
    {REST, 8}, {NOTE_E5, 4}, {NOTE_C5, 8}, {NOTE_D5, 8}, {NOTE_B4, -4},

    /* Bagian B (ulang 1) */
    {REST, 4}, {NOTE_G5, 8}, {NOTE_FS5, 8}, {NOTE_F5, 8}, {NOTE_DS5, 4}, {NOTE_E5, 8},
    {REST, 8}, {NOTE_GS4, 8}, {NOTE_A4, 8}, {NOTE_C5, 8}, {REST, 8}, {NOTE_A4, 8}, {NOTE_C5, 8}, {NOTE_D5, 8},
    {REST, 4}, {NOTE_G5, 8}, {NOTE_FS5, 8}, {NOTE_F5, 8}, {NOTE_DS5, 4}, {NOTE_E5, 8},
    {REST, 8}, {NOTE_C6, 4}, {NOTE_C6, 8}, {NOTE_C6, 4}, {REST, 4},

    /* Bagian B (ulang 2) */
    {REST, 4}, {NOTE_G5, 8}, {NOTE_FS5, 8}, {NOTE_F5, 8}, {NOTE_DS5, 4}, {NOTE_E5, 8},
    {REST, 8}, {NOTE_GS4, 8}, {NOTE_A4, 8}, {NOTE_C5, 8}, {REST, 8}, {NOTE_A4, 8}, {NOTE_C5, 8}, {NOTE_D5, 8},
    {REST, 4}, {NOTE_DS5, 4}, {REST, 8}, {NOTE_D5, -4},
    {NOTE_C5, 2}, {REST, 2},

    /* Bagian C */
    {NOTE_C5, 8}, {NOTE_C5, 4}, {NOTE_C5, 8}, {REST, 8}, {NOTE_C5, 8}, {NOTE_D5, 4},
    {NOTE_E5, 8}, {NOTE_C5, 4}, {NOTE_A4, 8}, {NOTE_G4, 2},
    {NOTE_C5, 8}, {NOTE_C5, 4}, {NOTE_C5, 8}, {REST, 8}, {NOTE_C5, 8}, {NOTE_D5, 8}, {NOTE_E5, 8},
    {REST, 1},

    {NOTE_C5, 8}, {NOTE_C5, 4}, {NOTE_C5, 8}, {REST, 8}, {NOTE_C5, 8}, {NOTE_D5, 4},
    {NOTE_E5, 8}, {NOTE_C5, 4}, {NOTE_A4, 8}, {NOTE_G4, 2},
    {NOTE_E5, 8}, {NOTE_E5, 8}, {REST, 8}, {NOTE_E5, 8}, {REST, 8}, {NOTE_C5, 8}, {NOTE_E5, 4},
    {NOTE_G5, 4}, {REST, 4}, {NOTE_G4, 4}, {REST, 4},

    /* Penutup */
    {NOTE_E5, 8}, {NOTE_C5, 4}, {NOTE_G4, 8}, {REST, 4}, {NOTE_GS4, 4},
    {NOTE_A4, 8}, {NOTE_F5, 4}, {NOTE_F5, 8}, {NOTE_A4, 2},
    {NOTE_B4, -8}, {NOTE_A5, -8}, {NOTE_A5, -8}, {NOTE_A5, -8}, {NOTE_G5, -8}, {NOTE_F5, -8},
    {NOTE_E5, 8}, {NOTE_C5, 4}, {NOTE_A4, 8}, {NOTE_G4, 2},

    {NOTE_E5, 8}, {NOTE_C5, 4}, {NOTE_G4, 8}, {REST, 4}, {NOTE_GS4, 4},
    {NOTE_A4, 8}, {NOTE_F5, 4}, {NOTE_F5, 8}, {NOTE_A4, 2},
    {NOTE_B4, 8}, {NOTE_F5, 4}, {NOTE_F5, 8}, {NOTE_F5, -8}, {NOTE_E5, -8}, {NOTE_D5, -8},
    {NOTE_C5, 8}, {NOTE_E4, 4}, {NOTE_E4, 8}, {NOTE_C4, 2},
};

void playMarioStartup(void *pvParameters)
{
    (void)pvParameters;
    const uint32_t tempo = 200;
    const uint32_t wholenote = (60000U * 4U) / tempo;
    const size_t total_notes = sizeof(MARIO_MELODY) / sizeof(MARIO_MELODY[0]);

    ESP_LOGI(TAG, "Memutar lagu Mario startup di GPIO%d...", BUZZER_PIN);

    for (size_t i = 0; i < total_notes; i++) {
        int8_t div = MARIO_MELODY[i].divider;
        uint32_t note_ms = (div > 0)
            ? (wholenote / (uint32_t)div)
            : ((wholenote / (uint32_t)(-div)) * 3U) / 2U;

        if (MARIO_MELODY[i].note != REST) {
            tone(BUZZER_PIN, MARIO_MELODY[i].note, (note_ms * 9U) / 10U);
        } else {
            noTone(BUZZER_PIN);
        }
        delay(note_ms);
    }

    noTone(BUZZER_PIN);
    ESP_LOGI(TAG, "Lagu Mario startup selesai.");
    vTaskDelete(NULL);
}

void scanWiFi(void *pvParameters)
{
    ESP_ERROR_CHECK(wifi_init());

    wifi_ap_info_t aps[MAX_SCAN_AP];

    while (1) {
        size_t count = 0;
        ESP_LOGI(TAG, "Memindai jaringan Wi-Fi...");

        esp_err_t err = wifi_scan(aps, MAX_SCAN_AP, &count, 10000);
        if (err == ESP_OK) {
            printf("\nDitemukan %u jaringan Wi-Fi:\n", (unsigned)count);
            printf("%-3s %-32s %-17s %3s %5s  %s\n",
                   "No", "SSID", "BSSID", "CH", "RSSI", "Auth");
            printf("--------------------------------------------------------------------------------\n");

            for (size_t i = 0; i < count; i++) {
                printf("%-3u %-32s %02X:%02X:%02X:%02X:%02X:%02X %3u %4d  %s\n",
                       (unsigned)(i + 1),
                       aps[i].ssid[0] ? aps[i].ssid : "<tersembunyi>",
                       aps[i].bssid[0], aps[i].bssid[1], aps[i].bssid[2],
                       aps[i].bssid[3], aps[i].bssid[4], aps[i].bssid[5],
                       aps[i].channel,
                       aps[i].rssi,
                       wifi_authmode_to_str(aps[i].authmode));
            }
            printf("\n");
        } else {
            ESP_LOGE(TAG, "Scan gagal: %s", esp_err_to_name(err));
        }

        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

void blink(void *pvParameters)
{
    pinMode(LED_BUILTIN, OUTPUT);
    while (1) {
        digitalWrite(LED_BUILTIN, HIGH);
        vTaskDelay(pdMS_TO_TICKS(500));
        digitalWrite(LED_BUILTIN, LOW);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void app_main(void) {
    xTaskCreate(playMarioStartup, "MarioStartup", 2048, NULL, 5, NULL);
    xTaskCreate(scanWiFi, "ScanWiFi", 4096, NULL, 5, NULL);
    xTaskCreate(blink, "Blink", 2048, NULL, 5, NULL);
}