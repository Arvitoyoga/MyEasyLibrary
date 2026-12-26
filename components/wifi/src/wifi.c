/*
 * wifi.c - Implementasi library Wi-Fi lengkap untuk ESP-IDF (v5.x dan v6.x).
 */
#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "wifi";

/* ------------------------------------------------------------------------ */
/*  Konstanta internal                                                      */
/* ------------------------------------------------------------------------ */

#define WIFI_CONNECTED_BIT   BIT0
#define WIFI_FAIL_BIT        BIT1
#define WIFI_SCAN_DONE_BIT   BIT2

#define NVS_NAMESPACE        "wifi_cfg"
#define NVS_KEY_SSID         "ssid"
#define NVS_KEY_PASS         "pass"

#define DEFAULT_SCAN_TIMEOUT_MS  10000U
#define DEFAULT_AP_IP            "192.168.4.1"
#define DEFAULT_AP_NETMASK       "255.255.255.0"

/* ------------------------------------------------------------------------ */
/*  State internal                                                          */
/* ------------------------------------------------------------------------ */

static bool s_initialized = false;
static bool s_wifi_started = false;
static bool s_sta_active = false;
static bool s_ap_active = false;

static volatile wifi_state_t s_state = WIFI_STATE_UNINIT;

static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static esp_event_handler_instance_t s_wifi_evt_inst = NULL;
static esp_event_handler_instance_t s_ip_evt_inst = NULL;

static SemaphoreHandle_t s_mutex = NULL;
static EventGroupHandle_t s_evt_group = NULL;

/* Pengaturan reconnect STA */
static bool s_sta_connect_requested = false;
static bool s_manual_disconnect = false;
static bool s_auto_reconnect = true;
static uint8_t s_max_retry = 0;
static uint8_t s_retry_count = 0;

/* Callback pengguna */
static wifi_event_cb_t s_user_cb = NULL;
static void *s_user_cb_data = NULL;

/* Callback scan async */
static wifi_scan_done_cb_t s_scan_cb = NULL;
static void *s_scan_cb_data = NULL;

/* Pengaturan RF opsional (diterapkan saat Wi-Fi start) */
static int8_t s_target_tx_power_dbm = 0;
static bool s_has_sta_bw = false;
static wifi_bandwidth_t s_sta_bw = WIFI_BW20;
static bool s_has_ap_bw = false;
static wifi_bandwidth_t s_ap_bw = WIFI_BW20;

/* ------------------------------------------------------------------------ */
/*  Helper internal                                                         */
/* ------------------------------------------------------------------------ */

static inline TickType_t ms_to_ticks(uint32_t ms)
{
    if (ms == WIFI_WAIT_FOREVER) {
        return portMAX_DELAY;
    }
    return pdMS_TO_TICKS(ms);
}

static void emit_event(const wifi_evt_t *evt)
{
    wifi_event_cb_t cb = s_user_cb;
    void *ud = s_user_cb_data;
    if (cb != NULL) {
        cb(evt, ud);
    }
}

static void copy_ap_record(wifi_ap_info_t *dst, const wifi_ap_record_t *src)
{
    memset(dst, 0, sizeof(*dst));
    memcpy(dst->ssid, src->ssid, WIFI_SSID_MAX_LEN);
    dst->ssid[WIFI_SSID_MAX_LEN] = '\0';
    memcpy(dst->bssid, src->bssid, 6);
    dst->channel = src->primary;
    dst->rssi = src->rssi;
    dst->authmode = src->authmode;
}

static esp_err_t ensure_nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "gagal hapus NVS");
        err = nvs_flash_init();
    }
    return err;
}

static esp_err_t ensure_wifi_mode(bool want_sta, bool want_ap)
{
    wifi_mode_t target_mode = WIFI_MODE_NULL;
    if (want_sta && want_ap) {
        target_mode = WIFI_MODE_APSTA;
    } else if (want_sta) {
        target_mode = WIFI_MODE_STA;
    } else if (want_ap) {
        target_mode = WIFI_MODE_AP;
    }

    if (target_mode == WIFI_MODE_NULL) {
        if (s_wifi_started) {
            ESP_RETURN_ON_ERROR(esp_wifi_stop(), TAG, "gagal stop Wi-Fi");
            s_wifi_started = false;
        }
        s_sta_active = false;
        s_ap_active = false;
        return ESP_OK;
    }

    wifi_mode_t cur_mode = WIFI_MODE_NULL;
    esp_wifi_get_mode(&cur_mode);
    if (cur_mode != target_mode) {
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(target_mode), TAG, "gagal set mode Wi-Fi");
    }

    s_sta_active = want_sta;
    s_ap_active = want_ap;
    return ESP_OK;
}

static esp_err_t ensure_wifi_started(void)
{
    if (!s_wifi_started) {
        ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "gagal start Wi-Fi");
        s_wifi_started = true;
    }
    if (s_target_tx_power_dbm >= 2) {
        esp_wifi_set_max_tx_power((int8_t)(s_target_tx_power_dbm * 4));
    }
    if (s_has_sta_bw && s_sta_active) {
        esp_wifi_set_bandwidth(WIFI_IF_STA, s_sta_bw);
    }
    if (s_has_ap_bw && s_ap_active) {
        esp_wifi_set_bandwidth(WIFI_IF_AP, s_ap_bw);
    }
    return ESP_OK;
}

static esp_err_t apply_wifi_mode(bool want_sta, bool want_ap)
{
    ESP_RETURN_ON_ERROR(ensure_wifi_mode(want_sta, want_ap), TAG, "gagal set mode");
    if (want_sta || want_ap) {
        return ensure_wifi_started();
    }
    return ESP_OK;
}

static esp_err_t configure_sta_ip(const wifi_static_ip_t *sip)
{
    if (sip == NULL || !sip->enabled) {
        esp_netif_dhcp_status_t status;
        if (esp_netif_dhcpc_get_status(s_sta_netif, &status) == ESP_OK &&
            status != ESP_NETIF_DHCP_STARTED) {
            esp_netif_dhcpc_start(s_sta_netif);
        }
        return ESP_OK;
    }

    if (sip->ip == NULL || sip->gateway == NULL || sip->netmask == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(sip->ip, &ip_info.ip), TAG, "IP statis tidak valid");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(sip->gateway, &ip_info.gw), TAG, "gateway tidak valid");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(sip->netmask, &ip_info.netmask), TAG, "netmask tidak valid");

    esp_err_t err = esp_netif_dhcpc_stop(s_sta_netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        return err;
    }
    ESP_RETURN_ON_ERROR(esp_netif_set_ip_info(s_sta_netif, &ip_info), TAG, "gagal set IP statis");

    /* Atur DNS utama (fallback ke gateway jika NULL) */
    esp_netif_dns_info_t dns = {0};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    const char *dns1_str = (sip->dns1 != NULL) ? sip->dns1 : sip->gateway;
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(dns1_str, &dns.ip.u_addr.ip4), TAG, "DNS1 tidak valid");
    ESP_RETURN_ON_ERROR(esp_netif_set_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns), TAG, "gagal set DNS1");

    if (sip->dns2 != NULL) {
        esp_netif_dns_info_t dns2 = {0};
        dns2.ip.type = ESP_IPADDR_TYPE_V4;
        ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(sip->dns2, &dns2.ip.u_addr.ip4), TAG, "DNS2 tidak valid");
        ESP_RETURN_ON_ERROR(esp_netif_set_dns_info(s_sta_netif, ESP_NETIF_DNS_BACKUP, &dns2), TAG, "gagal set DNS2");
    }

    return ESP_OK;
}

static esp_err_t configure_ap_ip(const wifi_ap_cfg_t *cfg)
{
    if (cfg->ip == NULL && cfg->gateway == NULL && cfg->netmask == NULL) {
        return ESP_OK;
    }

    const char *ip_str = (cfg->ip != NULL) ? cfg->ip : DEFAULT_AP_IP;
    const char *gw_str = (cfg->gateway != NULL) ? cfg->gateway : ip_str;
    const char *nm_str = (cfg->netmask != NULL) ? cfg->netmask : DEFAULT_AP_NETMASK;

    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(ip_str, &ip_info.ip), TAG, "IP AP tidak valid");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(gw_str, &ip_info.gw), TAG, "gateway AP tidak valid");
    ESP_RETURN_ON_ERROR(esp_netif_str_to_ip4(nm_str, &ip_info.netmask), TAG, "netmask AP tidak valid");

    esp_err_t err = esp_netif_dhcps_stop(s_ap_netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        return err;
    }
    ESP_RETURN_ON_ERROR(esp_netif_set_ip_info(s_ap_netif, &ip_info), TAG, "gagal set IP AP");
    ESP_RETURN_ON_ERROR(esp_netif_dhcps_start(s_ap_netif), TAG, "gagal start DHCP server AP");
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Event handler ESP-IDF                                                   */
/* ------------------------------------------------------------------------ */

static void handle_scan_done_event(void)
{
    uint16_t ap_num = 0;
    esp_wifi_scan_get_ap_num(&ap_num);

    wifi_scan_done_cb_t cb = s_scan_cb;
    void *cb_data = s_scan_cb_data;
    s_scan_cb = NULL;
    s_scan_cb_data = NULL;

    if (cb != NULL) {
        wifi_ap_info_t *list = NULL;
        uint16_t count = ap_num;
        if (count > 0) {
            wifi_ap_record_t *raw = calloc(count, sizeof(wifi_ap_record_t));
            list = calloc(count, sizeof(wifi_ap_info_t));
            if (raw != NULL && list != NULL) {
                if (esp_wifi_scan_get_ap_records(&count, raw) == ESP_OK) {
                    for (uint16_t i = 0; i < count; i++) {
                        copy_ap_record(&list[i], &raw[i]);
                    }
                } else {
                    count = 0;
                }
            } else {
                count = 0;
            }
            free(raw);
        }
        cb(list, count, cb_data);
        free(list);
    }

    xEventGroupSetBits(s_evt_group, WIFI_SCAN_DONE_BIT);

    wifi_evt_t out = {
        .id = WIFI_EVT_SCAN_DONE,
        .data.scan_done.ap_count = ap_num,
    };
    emit_event(&out);
}

static void wifi_event_handler(void *arg,
                               esp_event_base_t event_base,
                               int32_t event_id,
                               void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT) {
        switch (event_id) {
        case WIFI_EVENT_STA_START:
            if (s_sta_connect_requested) {
                esp_wifi_connect();
            }
            break;

        case WIFI_EVENT_STA_CONNECTED: {
            wifi_evt_t out = { .id = WIFI_EVT_STA_CONNECTED };
            emit_event(&out);
            break;
        }

        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *disc = (wifi_event_sta_disconnected_t *)event_data;
            uint8_t reason = (disc != NULL) ? disc->reason : 0;

            xEventGroupClearBits(s_evt_group, WIFI_CONNECTED_BIT);

            wifi_evt_t disc_evt = {
                .id = WIFI_EVT_STA_DISCONNECTED,
                .data.disconnected.reason = reason,
            };
            emit_event(&disc_evt);

            if (s_manual_disconnect) {
                s_state = WIFI_STATE_DISCONNECTED;
                break;
            }

            bool can_retry = s_auto_reconnect && (s_max_retry == 0 || s_retry_count < s_max_retry);
            if (can_retry) {
                s_retry_count++;
                s_state = WIFI_STATE_CONNECTING;
                ESP_LOGW(TAG, "Terputus (alasan: %s), mencoba ulang (%u)...",
                         wifi_disconnect_reason_to_str(reason), s_retry_count);
                esp_wifi_connect();
            } else {
                s_state = WIFI_STATE_DISCONNECTED;
                s_sta_connect_requested = false;
                xEventGroupSetBits(s_evt_group, WIFI_FAIL_BIT);
                ESP_LOGE(TAG, "Gagal terhubung (alasan: %s)", wifi_disconnect_reason_to_str(reason));

                wifi_evt_t fail_evt = { .id = WIFI_EVT_STA_CONNECT_FAILED };
                emit_event(&fail_evt);
            }
            break;
        }

        case WIFI_EVENT_AP_START: {
            wifi_evt_t out = { .id = WIFI_EVT_AP_STARTED };
            emit_event(&out);
            break;
        }

        case WIFI_EVENT_AP_STOP: {
            wifi_evt_t out = { .id = WIFI_EVT_AP_STOPPED };
            emit_event(&out);
            break;
        }

        case WIFI_EVENT_AP_STACONNECTED: {
            wifi_event_ap_staconnected_t *ev = (wifi_event_ap_staconnected_t *)event_data;
            wifi_evt_t out = { .id = WIFI_EVT_AP_STA_CONNECTED };
            if (ev != NULL) {
                memcpy(out.data.ap_sta.mac, ev->mac, 6);
                out.data.ap_sta.aid = ev->aid;
            }
            emit_event(&out);
            break;
        }

        case WIFI_EVENT_AP_STADISCONNECTED: {
            wifi_event_ap_stadisconnected_t *ev = (wifi_event_ap_stadisconnected_t *)event_data;
            wifi_evt_t out = { .id = WIFI_EVT_AP_STA_DISCONNECTED };
            if (ev != NULL) {
                memcpy(out.data.ap_sta.mac, ev->mac, 6);
                out.data.ap_sta.aid = ev->aid;
            }
            emit_event(&out);
            break;
        }

        case WIFI_EVENT_SCAN_DONE:
            handle_scan_done_event();
            break;

        default:
            break;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)event_data;
        s_retry_count = 0;
        s_state = WIFI_STATE_CONNECTED;
        xEventGroupClearBits(s_evt_group, WIFI_FAIL_BIT);
        xEventGroupSetBits(s_evt_group, WIFI_CONNECTED_BIT);

        wifi_evt_t out = { .id = WIFI_EVT_STA_GOT_IP };
        if (ev != NULL) {
            snprintf(out.data.got_ip.ip, sizeof(out.data.got_ip.ip),
                     IPSTR, IP2STR(&ev->ip_info.ip));
            ESP_LOGI(TAG, "Terhubung! IP: %s", out.data.got_ip.ip);
        }
        emit_event(&out);
    }
}

/* ------------------------------------------------------------------------ */
/*  Inisialisasi & Deinisialisasi                                           */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(ensure_nvs_init(), TAG, "gagal inisialisasi NVS");

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    s_mutex = xSemaphoreCreateMutex();
    s_evt_group = xEventGroupCreate();
    if (s_mutex == NULL || s_evt_group == NULL) {
        if (s_mutex) {
            vSemaphoreDelete(s_mutex);
            s_mutex = NULL;
        }
        if (s_evt_group) {
            vEventGroupDelete(s_evt_group);
            s_evt_group = NULL;
        }
        return ESP_ERR_NO_MEM;
    }

    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();
    if (s_sta_netif == NULL || s_ap_netif == NULL) {
        wifi_end();
        return ESP_FAIL;
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "gagal esp_wifi_init");

    ESP_RETURN_ON_ERROR(
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                            &wifi_event_handler, NULL, &s_wifi_evt_inst),
        TAG, "gagal daftar handler WIFI_EVENT");

    ESP_RETURN_ON_ERROR(
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                            &wifi_event_handler, NULL, &s_ip_evt_inst),
        TAG, "gagal daftar handler IP_EVENT");

    s_initialized = true;
    s_wifi_started = false;
    s_sta_active = false;
    s_ap_active = false;
    s_state = WIFI_STATE_IDLE;
    ESP_LOGI(TAG, "Wi-Fi diinisialisasi");
    return ESP_OK;
}

esp_err_t wifi_end(void)
{
    if (s_wifi_evt_inst != NULL) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_evt_inst);
        s_wifi_evt_inst = NULL;
    }
    if (s_ip_evt_inst != NULL) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_evt_inst);
        s_ip_evt_inst = NULL;
    }

    if (s_wifi_started) {
        esp_wifi_stop();
        s_wifi_started = false;
    }
    esp_wifi_deinit();

    if (s_sta_netif != NULL) {
        esp_netif_destroy_default_wifi(s_sta_netif);
        s_sta_netif = NULL;
    }
    if (s_ap_netif != NULL) {
        esp_netif_destroy_default_wifi(s_ap_netif);
        s_ap_netif = NULL;
    }

    if (s_evt_group != NULL) {
        vEventGroupDelete(s_evt_group);
        s_evt_group = NULL;
    }
    if (s_mutex != NULL) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }

    s_initialized = false;
    s_sta_active = false;
    s_ap_active = false;
    s_sta_connect_requested = false;
    s_state = WIFI_STATE_UNINIT;
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Mode Station (STA)                                                      */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_connect(const char *ssid, const char *password, uint32_t timeout_ms)
{
    wifi_sta_cfg_t cfg = WIFI_STA_CONFIG_DEFAULT(ssid, password);
    cfg.timeout_ms = timeout_ms;
    return wifi_connect_config(&cfg);
}

esp_err_t wifi_connect_config(const wifi_sta_cfg_t *cfg)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cfg == NULL || cfg->ssid == NULL || cfg->ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (strlen(cfg->ssid) > WIFI_SSID_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->password != NULL && strlen(cfg->password) > WIFI_PASS_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    /* Putuskan koneksi lama jika masih aktif */
    if (s_sta_active && s_wifi_started) {
        s_manual_disconnect = true;
        esp_wifi_disconnect();
    }

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.sta.ssid, cfg->ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    if (cfg->password != NULL && cfg->password[0] != '\0') {
        strncpy((char *)wifi_cfg.sta.password, cfg->password, sizeof(wifi_cfg.sta.password) - 1);
        wifi_cfg.sta.threshold.authmode =
            (cfg->auth_threshold != WIFI_AUTH_OPEN) ? cfg->auth_threshold : WIFI_AUTH_WPA2_PSK;
    } else {
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    }

    if (cfg->bssid_set) {
        memcpy(wifi_cfg.sta.bssid, cfg->bssid, 6);
        wifi_cfg.sta.bssid_set = true;
    }
    wifi_cfg.sta.channel = cfg->channel;

    s_auto_reconnect = cfg->auto_reconnect;
    s_max_retry = cfg->max_retry;
    s_retry_count = 0;
    s_manual_disconnect = false;
    s_sta_connect_requested = true;
    s_state = WIFI_STATE_CONNECTING;

    xEventGroupClearBits(s_evt_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

    if (cfg->hostname != NULL) {
        esp_netif_set_hostname(s_sta_netif, cfg->hostname);
    }

    esp_err_t err = configure_sta_ip(&cfg->static_ip);
    if (err == ESP_OK) {
        bool was_started = s_wifi_started;
        err = ensure_wifi_mode(true, s_ap_active);
        if (err == ESP_OK) {
            err = esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);
        }
        if (err == ESP_OK) {
            if (!was_started) {
                err = ensure_wifi_started(); /* memicu STA_START -> connect */
            } else {
                err = esp_wifi_connect();
            }
        }
    }

    xSemaphoreGive(s_mutex);

    if (err != ESP_OK) {
        s_state = WIFI_STATE_DISCONNECTED;
        s_sta_connect_requested = false;
        return err;
    }

    if (cfg->timeout_ms == 0) {
        return ESP_OK;
    }
    return wifi_wait_connected(cfg->timeout_ms);
}

esp_err_t wifi_disconnect(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_manual_disconnect = true;
    s_sta_connect_requested = false;
    esp_err_t err = ESP_OK;
    if (s_wifi_started && s_sta_active) {
        err = esp_wifi_disconnect();
    }
    s_sta_active = false;
    s_state = WIFI_STATE_DISCONNECTED;
    xEventGroupClearBits(s_evt_group, WIFI_CONNECTED_BIT);
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t wifi_wait_connected(uint32_t timeout_ms)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    EventBits_t bits = xEventGroupWaitBits(
        s_evt_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE,
        pdFALSE,
        ms_to_ticks(timeout_ms));

    if (bits & WIFI_CONNECTED_BIT) {
        return ESP_OK;
    }
    if (bits & WIFI_FAIL_BIT) {
        return ESP_FAIL;
    }
    return ESP_ERR_TIMEOUT;
}

/* ------------------------------------------------------------------------ */
/*  Mode Access Point (SoftAP)                                              */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_start_ap(const char *ssid, const char *password)
{
    wifi_ap_cfg_t cfg = WIFI_AP_CONFIG_DEFAULT(ssid, password);
    return wifi_start_ap_config(&cfg);
}

esp_err_t wifi_start_ap_config(const wifi_ap_cfg_t *cfg)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cfg == NULL || cfg->ssid == NULL || cfg->ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (strlen(cfg->ssid) > WIFI_SSID_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    bool has_pass = (cfg->password != NULL && cfg->password[0] != '\0');
    if (has_pass && (strlen(cfg->password) < 8 || strlen(cfg->password) > WIFI_PASS_MAX_LEN)) {
        ESP_LOGE(TAG, "Password SoftAP harus 8..64 karakter");
        return ESP_ERR_INVALID_ARG;
    }

    wifi_config_t wifi_cfg = {0};
    strncpy((char *)wifi_cfg.ap.ssid, cfg->ssid, sizeof(wifi_cfg.ap.ssid) - 1);
    wifi_cfg.ap.ssid_len = (uint8_t)strlen(cfg->ssid);
    wifi_cfg.ap.channel = (cfg->channel >= 1 && cfg->channel <= 13) ? cfg->channel : 1;
    wifi_cfg.ap.max_connection = (cfg->max_connections >= 1 && cfg->max_connections <= 10)
                                 ? cfg->max_connections : 4;
    wifi_cfg.ap.ssid_hidden = cfg->ssid_hidden ? 1 : 0;

    if (has_pass) {
        strncpy((char *)wifi_cfg.ap.password, cfg->password, sizeof(wifi_cfg.ap.password) - 1);
        wifi_cfg.ap.authmode = (cfg->authmode != WIFI_AUTH_OPEN) ? cfg->authmode : WIFI_AUTH_WPA2_PSK;
    } else {
        wifi_cfg.ap.authmode = WIFI_AUTH_OPEN;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);

    esp_err_t err = configure_ap_ip(cfg);
    if (err == ESP_OK) {
        err = ensure_wifi_mode(s_sta_active, true);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_AP, &wifi_cfg);
    }
    if (err == ESP_OK) {
        err = ensure_wifi_started();
    }

    xSemaphoreGive(s_mutex);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "SoftAP aktif: SSID=%s, kanal=%u", cfg->ssid, wifi_cfg.ap.channel);
    }
    return err;
}

esp_err_t wifi_stop_ap(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    esp_err_t err = apply_wifi_mode(s_sta_active, false);
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t wifi_ap_get_stations(wifi_ap_sta_info_t *list,
                               size_t max_count,
                               size_t *out_count)
{
    if (!s_initialized || !s_ap_active) {
        return ESP_ERR_INVALID_STATE;
    }
    if (list == NULL || max_count == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_sta_list_t raw = {0};
    ESP_RETURN_ON_ERROR(esp_wifi_ap_get_sta_list(&raw), TAG, "gagal ambil daftar klien AP");

    size_t n = (size_t)raw.num;
    if (n > max_count) {
        n = max_count;
    }

    for (size_t i = 0; i < n; i++) {
        memcpy(list[i].mac, raw.sta[i].mac, 6);
        list[i].rssi = raw.sta[i].rssi;
        uint16_t aid = 0;
        if (esp_wifi_ap_get_sta_aid(raw.sta[i].mac, &aid) == ESP_OK) {
            list[i].aid = aid;
        } else {
            list[i].aid = 0;
        }
    }

    if (out_count != NULL) {
        *out_count = n;
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Pemindaian Jaringan (Scan)                                              */
/* ------------------------------------------------------------------------ */

static esp_err_t start_scan_internal(const wifi_scan_cfg_t *cfg)
{
    if (!s_sta_active) {
        ESP_RETURN_ON_ERROR(apply_wifi_mode(true, s_ap_active), TAG, "gagal aktifkan mode STA untuk scan");
    }

    wifi_scan_config_t scan_cfg = {0};
    if (cfg != NULL) {
        scan_cfg.ssid = (uint8_t *)cfg->ssid;
        scan_cfg.channel = cfg->channel;
        scan_cfg.show_hidden = cfg->show_hidden;
        scan_cfg.scan_type = cfg->passive ? WIFI_SCAN_TYPE_PASSIVE : WIFI_SCAN_TYPE_ACTIVE;
        if (cfg->max_scan_time_ms > 0) {
            if (cfg->passive) {
                scan_cfg.scan_time.passive = cfg->max_scan_time_ms;
            } else {
                scan_cfg.scan_time.active.max = cfg->max_scan_time_ms;
            }
        }
    }

    xEventGroupClearBits(s_evt_group, WIFI_SCAN_DONE_BIT);
    return esp_wifi_scan_start(&scan_cfg, false);
}

esp_err_t wifi_scan(wifi_ap_info_t *results,
                    size_t max_results,
                    size_t *out_count,
                    uint32_t timeout_ms)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (results == NULL || max_results == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_scan_cb = NULL;
    s_scan_cb_data = NULL;
    esp_err_t err = start_scan_internal(NULL);
    xSemaphoreGive(s_mutex);

    if (err != ESP_OK) {
        return err;
    }

    uint32_t wait_ms = (timeout_ms == 0) ? DEFAULT_SCAN_TIMEOUT_MS : timeout_ms;
    EventBits_t bits = xEventGroupWaitBits(
        s_evt_group, WIFI_SCAN_DONE_BIT, pdTRUE, pdFALSE, ms_to_ticks(wait_ms));
    if (!(bits & WIFI_SCAN_DONE_BIT)) {
        esp_wifi_scan_stop();
        return ESP_ERR_TIMEOUT;
    }

    uint16_t found = 0;
    ESP_RETURN_ON_ERROR(esp_wifi_scan_get_ap_num(&found), TAG, "gagal ambil jumlah hasil scan");

    uint16_t to_read = (found < max_results) ? found : (uint16_t)max_results;
    if (to_read > 0) {
        wifi_ap_record_t *raw = calloc(to_read, sizeof(wifi_ap_record_t));
        if (raw == NULL) {
            return ESP_ERR_NO_MEM;
        }
        err = esp_wifi_scan_get_ap_records(&to_read, raw);
        if (err == ESP_OK) {
            for (uint16_t i = 0; i < to_read; i++) {
                copy_ap_record(&results[i], &raw[i]);
            }
        }
        free(raw);
        if (err != ESP_OK) {
            return err;
        }
    }

    if (out_count != NULL) {
        *out_count = to_read;
    }
    return ESP_OK;
}

esp_err_t wifi_scan_async(const wifi_scan_cfg_t *cfg,
                          wifi_scan_done_cb_t cb,
                          void *user_data)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_scan_cb = cb;
    s_scan_cb_data = user_data;
    esp_err_t err = start_scan_internal(cfg);
    if (err != ESP_OK) {
        s_scan_cb = NULL;
        s_scan_cb_data = NULL;
    }
    xSemaphoreGive(s_mutex);
    return err;
}

/* ------------------------------------------------------------------------ */
/*  Status, Informasi & Diagnostik                                          */
/* ------------------------------------------------------------------------ */

bool wifi_is_connected(void)
{
    return s_state == WIFI_STATE_CONNECTED;
}

wifi_state_t wifi_get_state(void)
{
    return s_state;
}

esp_err_t wifi_get_mode(wifi_mode_t *mode)
{
    if (!s_initialized || mode == NULL) {
        return (mode == NULL) ? ESP_ERR_INVALID_ARG : ESP_ERR_INVALID_STATE;
    }
    return esp_wifi_get_mode(mode);
}

esp_err_t wifi_get_ip(char *buf, size_t buf_len)
{
    if (!s_initialized || s_sta_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (buf == NULL || buf_len < WIFI_IP_STR_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(s_sta_netif, &ip_info), TAG, "gagal baca IP STA");
    snprintf(buf, buf_len, IPSTR, IP2STR(&ip_info.ip));
    return ESP_OK;
}

esp_err_t wifi_get_ip_info(wifi_ip_info_t *info)
{
    if (!s_initialized || s_sta_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(info, 0, sizeof(*info));
    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(s_sta_netif, &ip_info), TAG, "gagal baca info IP");

    snprintf(info->ip, sizeof(info->ip), IPSTR, IP2STR(&ip_info.ip));
    snprintf(info->netmask, sizeof(info->netmask), IPSTR, IP2STR(&ip_info.netmask));
    snprintf(info->gateway, sizeof(info->gateway), IPSTR, IP2STR(&ip_info.gw));

    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK) {
        snprintf(info->dns1, sizeof(info->dns1), IPSTR, IP2STR(&dns.ip.u_addr.ip4));
    }
    if (esp_netif_get_dns_info(s_sta_netif, ESP_NETIF_DNS_BACKUP, &dns) == ESP_OK) {
        snprintf(info->dns2, sizeof(info->dns2), IPSTR, IP2STR(&dns.ip.u_addr.ip4));
    }
    return ESP_OK;
}

esp_err_t wifi_get_ap_ip(char *buf, size_t buf_len)
{
    if (!s_initialized || s_ap_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (buf == NULL || buf_len < WIFI_IP_STR_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_netif_ip_info_t ip_info = {0};
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(s_ap_netif, &ip_info), TAG, "gagal baca IP AP");
    snprintf(buf, buf_len, IPSTR, IP2STR(&ip_info.ip));
    return ESP_OK;
}

esp_err_t wifi_get_mac(wifi_interface_t iface, uint8_t mac[6])
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (mac == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_wifi_get_mac(iface, mac);
}

esp_err_t wifi_get_mac_str(wifi_interface_t iface, char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len < WIFI_MAC_STR_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t mac[6] = {0};
    ESP_RETURN_ON_ERROR(wifi_get_mac(iface, mac), TAG, "gagal baca MAC");
    snprintf(buf, buf_len, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return ESP_OK;
}

esp_err_t wifi_get_rssi(int8_t *rssi)
{
    if (!s_initialized || !wifi_is_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (rssi == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_ap_record_t ap = {0};
    ESP_RETURN_ON_ERROR(esp_wifi_sta_get_ap_info(&ap), TAG, "gagal baca RSSI");
    *rssi = ap.rssi;
    return ESP_OK;
}

esp_err_t wifi_get_ap_info(wifi_ap_info_t *info)
{
    if (!s_initialized || !wifi_is_connected()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (info == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    wifi_ap_record_t ap = {0};
    ESP_RETURN_ON_ERROR(esp_wifi_sta_get_ap_info(&ap), TAG, "gagal baca info AP");
    copy_ap_record(info, &ap);
    return ESP_OK;
}

esp_err_t wifi_set_hostname(const char *hostname)
{
    if (!s_initialized || s_sta_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (hostname == NULL || hostname[0] == '\0' || strlen(hostname) > WIFI_HOSTNAME_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    return esp_netif_set_hostname(s_sta_netif, hostname);
}

esp_err_t wifi_get_hostname(char *buf, size_t buf_len)
{
    if (!s_initialized || s_sta_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (buf == NULL || buf_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    const char *hn = NULL;
    ESP_RETURN_ON_ERROR(esp_netif_get_hostname(s_sta_netif, &hn), TAG, "gagal baca hostname");
    if (hn == NULL) {
        buf[0] = '\0';
        return ESP_OK;
    }
    snprintf(buf, buf_len, "%s", hn);
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Manajemen Daya & TX Power                                               */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_set_power_save(wifi_ps_type_t mode)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_wifi_set_ps(mode);
}

esp_err_t wifi_set_bandwidth(wifi_interface_t iface, wifi_bandwidth_t bw)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (iface == WIFI_IF_STA) {
        s_has_sta_bw = true;
        s_sta_bw = bw;
    } else if (iface == WIFI_IF_AP) {
        s_has_ap_bw = true;
        s_ap_bw = bw;
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_wifi_started) {
        return esp_wifi_set_bandwidth(iface, bw);
    }
    return ESP_OK;
}

esp_err_t wifi_set_tx_power(int8_t power_dbm)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (power_dbm < 2 || power_dbm > 20) {
        return ESP_ERR_INVALID_ARG;
    }
    s_target_tx_power_dbm = power_dbm;
    if (s_wifi_started) {
        /* API ESP-IDF menggunakan satuan 0.25 dBm */
        return esp_wifi_set_max_tx_power((int8_t)(power_dbm * 4));
    }
    return ESP_OK;
}

esp_err_t wifi_get_tx_power(int8_t *power_dbm)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (power_dbm == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    int8_t raw = 0;
    ESP_RETURN_ON_ERROR(esp_wifi_get_max_tx_power(&raw), TAG, "gagal baca TX power");
    *power_dbm = (int8_t)(raw / 4);
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Penyimpanan Kredensial (NVS)                                            */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_save_credentials(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0' || strlen(ssid) > WIFI_SSID_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    if (password != NULL && strlen(password) > WIFI_PASS_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(ensure_nvs_init(), TAG, "gagal init NVS");

    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h), TAG, "gagal buka NVS");

    esp_err_t err = nvs_set_str(h, NVS_KEY_SSID, ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(h, NVS_KEY_PASS, (password != NULL) ? password : "");
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

esp_err_t wifi_load_credentials(char *ssid, size_t ssid_len,
                                char *password, size_t pass_len)
{
    if (ssid == NULL || ssid_len < 2 || password == NULL || pass_len < 1) {
        return ESP_ERR_INVALID_ARG;
    }

    ESP_RETURN_ON_ERROR(ensure_nvs_init(), TAG, "gagal init NVS");

    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NVS_NAMESPACE, NVS_READONLY, &h), TAG, "kredensial belum tersimpan");

    size_t s_len = ssid_len;
    esp_err_t err = nvs_get_str(h, NVS_KEY_SSID, ssid, &s_len);
    if (err == ESP_OK) {
        size_t p_len = pass_len;
        err = nvs_get_str(h, NVS_KEY_PASS, password, &p_len);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            password[0] = '\0';
            err = ESP_OK;
        }
    }
    nvs_close(h);
    return err;
}

esp_err_t wifi_clear_credentials(void)
{
    ESP_RETURN_ON_ERROR(ensure_nvs_init(), TAG, "gagal init NVS");

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        return err;
    }

    nvs_erase_all(h);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t wifi_connect_saved(uint32_t timeout_ms)
{
    char ssid[WIFI_SSID_MAX_LEN + 1] = {0};
    char pass[WIFI_PASS_MAX_LEN + 1] = {0};
    ESP_RETURN_ON_ERROR(
        wifi_load_credentials(ssid, sizeof(ssid), pass, sizeof(pass)),
        TAG, "gagal muat kredensial dari NVS");
    return wifi_connect(ssid, pass, timeout_ms);
}

/* ------------------------------------------------------------------------ */
/*  Event Callback & Utilitas                                               */
/* ------------------------------------------------------------------------ */

esp_err_t wifi_register_event_cb(wifi_event_cb_t cb, void *user_data)
{
    s_user_cb = cb;
    s_user_cb_data = user_data;
    return ESP_OK;
}

const char *wifi_authmode_to_str(wifi_auth_mode_t authmode)
{
    switch (authmode) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA_PSK";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2_PSK";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA_WPA2_PSK";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2_ENTERPRISE";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3_PSK";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2_WPA3_PSK";
    case WIFI_AUTH_WAPI_PSK:        return "WAPI_PSK";
    case WIFI_AUTH_OWE:             return "OWE";
    default:                        return "UNKNOWN";
    }
}

const char *wifi_disconnect_reason_to_str(uint8_t reason)
{
    switch (reason) {
    case WIFI_REASON_UNSPECIFIED:              return "UNSPECIFIED";
    case WIFI_REASON_AUTH_EXPIRE:              return "AUTH_EXPIRE";
    case WIFI_REASON_AUTH_LEAVE:               return "AUTH_LEAVE";
    case 4: /* WIFI_REASON_ASSOC_EXPIRE */   return "ASSOC_EXPIRE";
    case WIFI_REASON_ASSOC_TOOMANY:            return "ASSOC_TOOMANY";
    case 6: /* WIFI_REASON_NOT_AUTHED */     return "NOT_AUTHED";
    case 7: /* WIFI_REASON_NOT_ASSOCED */    return "NOT_ASSOCED";
    case WIFI_REASON_ASSOC_LEAVE:              return "ASSOC_LEAVE";
    case WIFI_REASON_ASSOC_NOT_AUTHED:         return "ASSOC_NOT_AUTHED";
    case WIFI_REASON_NO_AP_FOUND:              return "NO_AP_FOUND";
    case WIFI_REASON_AUTH_FAIL:                return "AUTH_FAIL";
    case WIFI_REASON_ASSOC_FAIL:               return "ASSOC_FAIL";
    case WIFI_REASON_HANDSHAKE_TIMEOUT:        return "HANDSHAKE_TIMEOUT";
    case WIFI_REASON_CONNECTION_FAIL:          return "CONNECTION_FAIL";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:   return "4WAY_HANDSHAKE_TIMEOUT";
    case WIFI_REASON_BEACON_TIMEOUT:           return "BEACON_TIMEOUT";
    default:                                   return "OTHER";
    }
}
