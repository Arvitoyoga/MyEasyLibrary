/*
 * ota.h - Library OTA (Over-The-Air) & Domain lokal (.local) untuk ESP32
 *         (ESP-IDF v5.x dan v6.x).
 *
 * Dirancang agar bekerja langsung bersama komponen `wifi`:
 *   1. Mode Pull : ESP32 mengunduh .bin dari URL HTTP/HTTPS.
 *   2. Mode Push : HTTP Server di ESP32 (upload via browser atau curl).
 *   3. Domain    : Responder mDNS ringan agar ESP32 bisa diakses lewat
 *                  nama domain seperti `http://esp32.local`.
 *
 * Cara pakai paling singkat (dengan wifi.h):
 *
 *     ESP_ERROR_CHECK(wifi_init());
 *     ESP_ERROR_CHECK(wifi_connect("NamaWiFi", "password123", 15000));
 *
 *     ota_server_cfg_t cfg = OTA_SERVER_CONFIG_DEFAULT("esp32");
 *     ota_handle_t srv;
 *     ESP_ERROR_CHECK(ota_server_start(&cfg, &srv));
 *     // Sekarang bisa upload firmware ke: http://esp32.local/ (browser)
 *     // atau: curl -X POST --data-binary @build/app.bin http://esp32.local/ota
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------ */
/*  Konstanta & Enum                                                        */
/* ------------------------------------------------------------------------ */

#define OTA_DEFAULT_PORT      80
#define OTA_DEFAULT_DOMAIN    "esp32"

typedef enum {
    OTA_EVT_START = 0,     /**< Proses OTA dimulai                      */
    OTA_EVT_PROGRESS,      /**< Progres penulisan firmware              */
    OTA_EVT_SUCCESS,       /**< OTA selesai & valid (siap reboot)       */
    OTA_EVT_FAILED,        /**< OTA gagal                               */
} ota_evt_id_t;

typedef struct {
    ota_evt_id_t id;
    size_t bytes_written;
    size_t total_bytes;    /**< 0 jika ukuran total tidak diketahui     */
    esp_err_t err;         /**< Kode error pada OTA_EVT_FAILED          */
} ota_evt_t;

typedef void (*ota_event_cb_t)(const ota_evt_t *evt, void *user_data);

/* ------------------------------------------------------------------------ */
/*  Struct konfigurasi & info                                               */
/* ------------------------------------------------------------------------ */

/** Konfigurasi mode Pull (download dari server HTTP/HTTPS). */
typedef struct {
    const char *cert_pem;      /**< Sertifikat CA untuk HTTPS (NULL = HTTP/skip) */
    uint32_t timeout_ms;       /**< Timeout HTTP (0 = default 10000 ms)          */
    bool auto_reboot;          /**< true = otomatis esp_restart() setelah sukses */
    ota_event_cb_t event_cb;   /**< Callback progres opsional                    */
    void *user_data;
} ota_pull_cfg_t;

#define OTA_PULL_CONFIG_DEFAULT() { \
    .cert_pem = NULL,               \
    .timeout_ms = 10000,            \
    .auto_reboot = true,            \
    .event_cb = NULL,               \
    .user_data = NULL,              \
}

/** Konfigurasi mode Push (HTTP Server di ESP32). */
typedef struct {
    uint16_t port;             /**< Port HTTP server (0 = default 80)            */
    const char *domain;        /**< Domain mDNS tanpa ".local" (NULL = nonaktif) */
    bool auto_reboot;          /**< true = otomatis reboot setelah upload sukses */
    ota_event_cb_t event_cb;   /**< Callback progres opsional                    */
    void *user_data;
} ota_server_cfg_t;

#define OTA_SERVER_CONFIG_DEFAULT(_domain) { \
    .port = OTA_DEFAULT_PORT,                \
    .domain = (_domain),                     \
    .auto_reboot = true,                     \
    .event_cb = NULL,                        \
    .user_data = NULL,                       \
}

/** Informasi firmware & partisi yang sedang berjalan. */
typedef struct {
    char project_name[32];
    char version[32];
    char compile_date[16];
    char compile_time[16];
    char partition_label[17];
    bool pending_verify;       /**< true jika baru OTA & butuh ota_mark_valid()  */
} ota_app_info_t;

/** Handle HTTP OTA server. */
typedef struct ota_server_ctx *ota_handle_t;

/* ------------------------------------------------------------------------ */
/*  API Mode Pull (Download dari URL)                                       */
/* ------------------------------------------------------------------------ */

/** Unduh dan flash firmware dari URL secara blocking. */
esp_err_t ota_pull(const char *url, const ota_pull_cfg_t *cfg);

/** Unduh dan flash firmware dari URL di background task. */
esp_err_t ota_pull_async(const char *url, const ota_pull_cfg_t *cfg);

/* ------------------------------------------------------------------------ */
/*  API Mode Push (HTTP Server + Web Upload)                                */
/* ------------------------------------------------------------------------ */

/** Jalankan HTTP OTA server (dan domain .local jika cfg->domain diisi). */
esp_err_t ota_server_start(const ota_server_cfg_t *cfg, ota_handle_t *out_srv);

/** Hentikan HTTP OTA server (dan domain .local jika dijalankan olehnya). */
esp_err_t ota_server_stop(ota_handle_t srv);

/* ------------------------------------------------------------------------ */
/*  API Domain Lokal (.local / mDNS)                                        */
/* ------------------------------------------------------------------------ */

/**
 * @brief Aktifkan domain lokal `<hostname>.local` (mDNS A-record responder).
 * Otomatis memakai IP STA jika terhubung, atau IP SoftAP jika STA belum konek.
 */
esp_err_t ota_start_domain(const char *hostname);

/** Hentikan responder domain lokal. */
esp_err_t ota_stop_domain(void);

/* ------------------------------------------------------------------------ */
/*  Rollback & Informasi Partisi                                            */
/* ------------------------------------------------------------------------ */

/** Tandai firmware saat ini valid agar tidak di-rollback saat reboot. */
esp_err_t ota_mark_valid(void);

/** Batalkan firmware saat ini dan reboot ke partisi sebelumnya. */
esp_err_t ota_rollback(void);

/** Ambil informasi firmware dan partisi yang sedang aktif. */
esp_err_t ota_get_running_info(ota_app_info_t *info);

/**
 * @brief Aktifkan/nonaktifkan Serial Monitor via Wi-Fi pada halaman web OTA.
 * Log ESP_LOGx tetap tampil di USB/UART dan ikut dikirim ke Web UI (/logs).
 */
esp_err_t ota_enable_web_serial(bool enable);

#ifdef __cplusplus
}
#endif
