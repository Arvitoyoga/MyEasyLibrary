/*
 * wifi.h - Library Wi-Fi lengkap untuk ESP32 (ESP-IDF v5.x dan v6.x).
 *
 * Mendukung mode Station (STA), SoftAP, AP+STA sekaligus, pemindaian jaringan
 * (blocking & async), IP statis, penyimpanan kredensial di NVS, manajemen daya,
 * serta event callback yang mudah digunakan.
 *
 * Cara pakai paling singkat (Station):
 *
 *     ESP_ERROR_CHECK(wifi_init());
 *     if (wifi_connect("NamaWiFi", "password123", 15000) == ESP_OK) {
 *         char ip[16];
 *         wifi_get_ip(ip, sizeof(ip));
 *         printf("Terhubung! IP: %s\n", ip);
 *     }
 *
 * Cara pakai SoftAP:
 *
 *     ESP_ERROR_CHECK(wifi_init());
 *     ESP_ERROR_CHECK(wifi_start_ap("ESP32-AP", "12345678"));
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------ */
/*  Konstanta                                                               */
/* ------------------------------------------------------------------------ */

#define WIFI_WAIT_FOREVER       0xFFFFFFFFu /* timeout tak terbatas          */
#define WIFI_SSID_MAX_LEN       32          /* panjang maksimum SSID         */
#define WIFI_PASS_MAX_LEN       64          /* panjang maksimum password     */
#define WIFI_IP_STR_LEN         16          /* "255.255.255.255\0"           */
#define WIFI_MAC_STR_LEN        18          /* "AA:BB:CC:DD:EE:FF\0"         */
#define WIFI_HOSTNAME_MAX_LEN   32          /* panjang maksimum hostname     */

/* ------------------------------------------------------------------------ */
/*  Enum status dan event                                                   */
/* ------------------------------------------------------------------------ */

/** Status koneksi Wi-Fi Station saat ini. */
typedef enum {
    WIFI_STATE_UNINIT = 0,     /**< Belum diinisialisasi                    */
    WIFI_STATE_IDLE,           /**< Sudah init, belum terhubung             */
    WIFI_STATE_CONNECTING,     /**< Sedang menghubungkan / menunggu IP      */
    WIFI_STATE_CONNECTED,      /**< Terhubung dan sudah mendapat IP         */
    WIFI_STATE_DISCONNECTED,   /**< Terputus atau gagal terhubung           */
} wifi_state_t;

/** Event yang dikirim ke callback pengguna. */
typedef enum {
    WIFI_EVT_STA_CONNECTED = 0,    /**< Terasosiasi dengan AP (belum dapat IP) */
    WIFI_EVT_STA_GOT_IP,           /**< Mendapat alamat IPv4                   */
    WIFI_EVT_STA_DISCONNECTED,     /**< Terputus dari AP                       */
    WIFI_EVT_STA_CONNECT_FAILED,   /**< Gagal terhubung setelah batas retry    */
    WIFI_EVT_AP_STARTED,           /**< SoftAP aktif                           */
    WIFI_EVT_AP_STOPPED,           /**< SoftAP dimatikan                       */
    WIFI_EVT_AP_STA_CONNECTED,     /**< Klien terhubung ke SoftAP              */
    WIFI_EVT_AP_STA_DISCONNECTED,  /**< Klien terputus dari SoftAP             */
    WIFI_EVT_SCAN_DONE,            /**< Pemindaian jaringan selesai            */
} wifi_evt_id_t;

/* ------------------------------------------------------------------------ */
/*  Struct data dan konfigurasi                                             */
/* ------------------------------------------------------------------------ */

/** Konfigurasi IP statis IPv4. Semua field berupa string "x.x.x.x". */
typedef struct {
    bool enabled;              /**< true = pakai IP statis, false = DHCP    */
    const char *ip;            /**< Contoh: "192.168.1.50"                  */
    const char *gateway;       /**< Contoh: "192.168.1.1"                   */
    const char *netmask;       /**< Contoh: "255.255.255.0"                 */
    const char *dns1;          /**< Opsional (NULL = pakai gateway)         */
    const char *dns2;          /**< Opsional (NULL = tidak diset)           */
} wifi_static_ip_t;

/** Konfigurasi lengkap mode Station (STA). */
typedef struct {
    const char *ssid;                  /**< Nama SSID target (wajib)        */
    const char *password;              /**< Password (NULL/"" = open)       */
    uint8_t bssid[6];                  /**< MAC AP target (jika bssid_set)  */
    bool bssid_set;                    /**< true = kunci ke BSSID tertentu  */
    uint8_t channel;                   /**< Kanal AP (0 = otomatis)         */
    wifi_auth_mode_t auth_threshold;   /**< Minimum keamanan (0 = auto)     */
    bool auto_reconnect;               /**< Otomatis reconnect jika putus   */
    uint8_t max_retry;                 /**< Batas retry (0 = tanpa batas)   */
    wifi_static_ip_t static_ip;        /**< Pengaturan IP statis            */
    const char *hostname;              /**< Hostname DHCP (NULL = default)  */
    uint32_t timeout_ms;               /**< 0 = non-blocking, >0 = tunggu   */
} wifi_sta_cfg_t;

/** Macro konfigurasi STA default (auto_reconnect aktif, timeout 15 detik). */
#define WIFI_STA_CONFIG_DEFAULT(_ssid, _pass) { \
    .ssid = (_ssid),                            \
    .password = (_pass),                        \
    .bssid = {0},                               \
    .bssid_set = false,                         \
    .channel = 0,                               \
    .auth_threshold = WIFI_AUTH_OPEN,           \
    .auto_reconnect = true,                     \
    .max_retry = 0,                             \
    .static_ip = { .enabled = false },          \
    .hostname = NULL,                           \
    .timeout_ms = 15000,                        \
}

/** Konfigurasi lengkap mode Access Point (SoftAP). */
typedef struct {
    const char *ssid;          /**< Nama SSID AP (wajib)                    */
    const char *password;      /**< Password min 8 karakter (NULL = OPEN)   */
    uint8_t channel;           /**< Kanal 1..13 (0 = default kanal 1)       */
    uint8_t max_connections;   /**< Maks klien 1..10 (0 = default 4)        */
    bool ssid_hidden;          /**< true = sembunyikan SSID                 */
    wifi_auth_mode_t authmode; /**< Mode auth (0 = otomatis dari password)  */
    const char *ip;            /**< IP AP (NULL = default "192.168.4.1")    */
    const char *gateway;       /**< Gateway AP (NULL = sama dengan ip)      */
    const char *netmask;       /**< Netmask AP (NULL = "255.255.255.0")     */
} wifi_ap_cfg_t;

/** Macro konfigurasi SoftAP default. */
#define WIFI_AP_CONFIG_DEFAULT(_ssid, _pass) {  \
    .ssid = (_ssid),                            \
    .password = (_pass),                        \
    .channel = 1,                               \
    .max_connections = 4,                       \
    .ssid_hidden = false,                       \
    .authmode = WIFI_AUTH_OPEN,                 \
    .ip = NULL,                                 \
    .gateway = NULL,                            \
    .netmask = NULL,                            \
}

/** Konfigurasi pemindaian jaringan. */
typedef struct {
    const char *ssid;          /**< Filter SSID tertentu (NULL = semua)     */
    uint8_t channel;           /**< Filter kanal (0 = semua kanal)          */
    bool show_hidden;          /**< true = tampilkan SSID tersembunyi       */
    bool passive;              /**< true = passive scan, false = active     */
    uint32_t max_scan_time_ms; /**< Waktu maks per kanal (0 = default IDF)  */
} wifi_scan_cfg_t;

#define WIFI_SCAN_CONFIG_DEFAULT() { \
    .ssid = NULL,                    \
    .channel = 0,                    \
    .show_hidden = false,            \
    .passive = false,                \
    .max_scan_time_ms = 0,           \
}

/** Informasi AP hasil scan atau AP yang sedang terhubung. */
typedef struct {
    char ssid[WIFI_SSID_MAX_LEN + 1];  /**< Nama SSID (null-terminated)     */
    uint8_t bssid[6];                  /**< Alamat MAC AP                   */
    uint8_t channel;                   /**< Kanal Wi-Fi                     */
    int8_t rssi;                       /**< Kekuatan sinyal (dBm)           */
    wifi_auth_mode_t authmode;         /**< Jenis keamanan                  */
} wifi_ap_info_t;

/** Informasi klien yang terhubung ke SoftAP. */
typedef struct {
    uint8_t mac[6];                    /**< Alamat MAC klien                */
    uint16_t aid;                      /**< Association ID                  */
    int8_t rssi;                       /**< Kekuatan sinyal klien (dBm)     */
} wifi_ap_sta_info_t;

/** Informasi alamat IPv4 lengkap. */
typedef struct {
    char ip[WIFI_IP_STR_LEN];
    char netmask[WIFI_IP_STR_LEN];
    char gateway[WIFI_IP_STR_LEN];
    char dns1[WIFI_IP_STR_LEN];
    char dns2[WIFI_IP_STR_LEN];
} wifi_ip_info_t;

/** Data payload untuk event callback. */
typedef struct {
    wifi_evt_id_t id;
    union {
        struct {
            char ip[WIFI_IP_STR_LEN];
        } got_ip;
        struct {
            uint8_t reason;
        } disconnected;
        struct {
            uint8_t mac[6];
            uint8_t aid;
        } ap_sta;
        struct {
            uint16_t ap_count;
        } scan_done;
    } data;
} wifi_evt_t;

/* ------------------------------------------------------------------------ */
/*  Callback                                                                */
/* ------------------------------------------------------------------------ */

/** Callback untuk event Wi-Fi. */
typedef void (*wifi_event_cb_t)(const wifi_evt_t *evt, void *user_data);

/** Callback saat pemindaian asynchronous selesai. */
typedef void (*wifi_scan_done_cb_t)(const wifi_ap_info_t *results,
                                    size_t count,
                                    void *user_data);

/* ------------------------------------------------------------------------ */
/*  Inisialisasi & Deinisialisasi                                           */
/* ------------------------------------------------------------------------ */

/**
 * @brief Inisialisasi NVS, netif, event loop, dan driver Wi-Fi.
 * Aman dipanggil lebih dari sekali (idempoten).
 */
esp_err_t wifi_init(void);

/**
 * @brief Hentikan Wi-Fi, hapus event handler, dan bebaskan resource.
 */
esp_err_t wifi_end(void);

/* ------------------------------------------------------------------------ */
/*  Mode Station (STA)                                                      */
/* ------------------------------------------------------------------------ */

/**
 * @brief Hubungkan ke AP secara singkat dengan pengaturan default.
 * @param ssid       Nama SSID target.
 * @param password   Password (NULL atau "" untuk jaringan terbuka).
 * @param timeout_ms Batas tunggu dalam ms (0 = langsung kembali, WIFI_WAIT_FOREVER = tunggu terus).
 */
esp_err_t wifi_connect(const char *ssid, const char *password, uint32_t timeout_ms);

/**
 * @brief Hubungkan ke AP dengan konfigurasi lengkap.
 */
esp_err_t wifi_connect_config(const wifi_sta_cfg_t *cfg);

/**
 * @brief Putuskan koneksi STA dan nonaktifkan auto-reconnect.
 */
esp_err_t wifi_disconnect(void);

/**
 * @brief Tunggu hingga STA terhubung dan mendapat IP.
 * @return ESP_OK jika terhubung, ESP_ERR_TIMEOUT jika waktu habis, ESP_FAIL jika gagal.
 */
esp_err_t wifi_wait_connected(uint32_t timeout_ms);

/* ------------------------------------------------------------------------ */
/*  Mode Access Point (SoftAP)                                              */
/* ------------------------------------------------------------------------ */

/**
 * @brief Aktifkan SoftAP dengan konfigurasi default.
 * Jika STA sedang aktif, mode otomatis berpindah ke AP+STA.
 */
esp_err_t wifi_start_ap(const char *ssid, const char *password);

/**
 * @brief Aktifkan SoftAP dengan konfigurasi lengkap.
 */
esp_err_t wifi_start_ap_config(const wifi_ap_cfg_t *cfg);

/**
 * @brief Matikan SoftAP. Jika STA masih aktif, kembali ke mode STA.
 */
esp_err_t wifi_stop_ap(void);

/**
 * @brief Ambil daftar klien yang sedang terhubung ke SoftAP.
 */
esp_err_t wifi_ap_get_stations(wifi_ap_sta_info_t *list,
                               size_t max_count,
                               size_t *out_count);

/* ------------------------------------------------------------------------ */
/*  Pemindaian Jaringan (Scan)                                              */
/* ------------------------------------------------------------------------ */

/**
 * @brief Pindai jaringan Wi-Fi sekitar secara synchronous (blocking).
 * @param results     Array penampung hasil scan.
 * @param max_results Kapasitas array results.
 * @param out_count   Jumlah AP yang ditemukan (boleh NULL).
 * @param timeout_ms  Batas waktu tunggu scan (0 = default 10000 ms).
 */
esp_err_t wifi_scan(wifi_ap_info_t *results,
                    size_t max_results,
                    size_t *out_count,
                    uint32_t timeout_ms);

/**
 * @brief Pindai jaringan Wi-Fi secara asynchronous dengan callback.
 * @param cfg       Konfigurasi scan (NULL = default).
 * @param cb        Callback yang dipanggil saat scan selesai (wajib).
 * @param user_data Pointer opsional diteruskan ke callback.
 */
esp_err_t wifi_scan_async(const wifi_scan_cfg_t *cfg,
                          wifi_scan_done_cb_t cb,
                          void *user_data);

/* ------------------------------------------------------------------------ */
/*  Status, Informasi & Diagnostik                                          */
/* ------------------------------------------------------------------------ */

/** Cek apakah STA sedang terhubung dan sudah mendapat IP. */
bool wifi_is_connected(void);

/** Ambil status koneksi STA saat ini. */
wifi_state_t wifi_get_state(void);

/** Ambil mode Wi-Fi aktif (WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA, dll). */
esp_err_t wifi_get_mode(wifi_mode_t *mode);

/** Ambil alamat IPv4 STA dalam bentuk string ("192.168.1.10"). */
esp_err_t wifi_get_ip(char *buf, size_t buf_len);

/** Ambil informasi IP lengkap STA (IP, netmask, gateway, DNS1, DNS2). */
esp_err_t wifi_get_ip_info(wifi_ip_info_t *info);

/** Ambil alamat IPv4 SoftAP dalam bentuk string. */
esp_err_t wifi_get_ap_ip(char *buf, size_t buf_len);

/** Ambil alamat MAC interface (WIFI_IF_STA atau WIFI_IF_AP). */
esp_err_t wifi_get_mac(wifi_interface_t iface, uint8_t mac[6]);

/** Ambil alamat MAC dalam format string "AA:BB:CC:DD:EE:FF". */
esp_err_t wifi_get_mac_str(wifi_interface_t iface, char *buf, size_t buf_len);

/** Ambil nilai RSSI (dBm) dari koneksi STA saat ini. */
esp_err_t wifi_get_rssi(int8_t *rssi);

/** Ambil informasi AP yang sedang terhubung. */
esp_err_t wifi_get_ap_info(wifi_ap_info_t *info);

/** Atur hostname DHCP untuk interface STA. */
esp_err_t wifi_set_hostname(const char *hostname);

/** Ambil hostname DHCP interface STA saat ini. */
esp_err_t wifi_get_hostname(char *buf, size_t buf_len);

/* ------------------------------------------------------------------------ */
/*  Manajemen Daya & TX Power                                               */
/* ------------------------------------------------------------------------ */

/** Atur mode hemat daya Wi-Fi (WIFI_PS_NONE, WIFI_PS_MIN_MODEM, WIFI_PS_MAX_MODEM). */
esp_err_t wifi_set_power_save(wifi_ps_type_t mode);

/** Atur lebar kanal Wi-Fi (WIFI_BW20 atau WIFI_BW40) untuk STA/AP. */
esp_err_t wifi_set_bandwidth(wifi_interface_t iface, wifi_bandwidth_t bw);

/** Atur daya pancar maksimum dalam dBm (rentang umum 2..20 dBm). */
esp_err_t wifi_set_tx_power(int8_t power_dbm);

/** Baca daya pancar maksimum saat ini dalam dBm. */
esp_err_t wifi_get_tx_power(int8_t *power_dbm);

/* ------------------------------------------------------------------------ */
/*  Penyimpanan Kredensial (NVS)                                            */
/* ------------------------------------------------------------------------ */

/** Simpan SSID dan password STA ke NVS. */
esp_err_t wifi_save_credentials(const char *ssid, const char *password);

/** Muat SSID dan password STA dari NVS. */
esp_err_t wifi_load_credentials(char *ssid, size_t ssid_len,
                                char *password, size_t pass_len);

/** Hapus kredensial tersimpan dari NVS. */
esp_err_t wifi_clear_credentials(void);

/** Muat kredensial dari NVS lalu hubungkan ke AP. */
esp_err_t wifi_connect_saved(uint32_t timeout_ms);

/* ------------------------------------------------------------------------ */
/*  Event Callback & Utilitas                                               */
/* ------------------------------------------------------------------------ */

/** Daftarkan callback untuk memantau event Wi-Fi (NULL untuk menghapus). */
esp_err_t wifi_register_event_cb(wifi_event_cb_t cb, void *user_data);

/** Konversi enum wifi_auth_mode_t ke string yang mudah dibaca. */
const char *wifi_authmode_to_str(wifi_auth_mode_t authmode);

/** Konversi kode alasan putus koneksi (wifi_err_reason_t) ke string. */
const char *wifi_disconnect_reason_to_str(uint8_t reason);

#ifdef __cplusplus
}
#endif
