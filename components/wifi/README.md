# Wi-Fi Library untuk ESP32

Library Wi-Fi lengkap untuk ESP32 yang kompatibel dengan ESP-IDF 5.x dan 6.x.

Fitur utama:

- inisialisasi otomatis NVS, `esp_netif`, event loop, dan driver Wi-Fi
- mode Station (STA) dengan auto-reconnect, batas retry, dan dukungan IP statis
- mode Access Point (SoftAP) dengan pengaturan kanal, batas klien, IP kustom, dan daftar klien terhubung
- dukungan mode ganda AP+STA secara otomatis saat keduanya aktif
- pemindaian jaringan (scan) secara blocking maupun asynchronous dengan callback
- penyimpanan & pemuatan kredensial Wi-Fi di NVS (`wifi_save_credentials()`, `wifi_connect_saved()`)
- informasi status, IP, MAC, RSSI, hostname, serta event callback terpadu
- pengaturan mode hemat daya (`WIFI_PS_*`) dan daya pancar TX (dBm)

---

## Struktur komponen

```text
components/
└── wifi/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── wifi.h
    └── src/
        └── wifi.c
```

Catatan: nama file source yang dipakai adalah `wifi.c`, sedangkan header utamanya adalah `wifi.h`.

---

## Instalasi

Letakkan folder `wifi` di dalam folder `components/` project ESP-IDF Anda.

Contoh struktur project:

```text
my_project/
├── CMakeLists.txt
├── main/
│   └── main.c
└── components/
    └── wifi/
        ├── CMakeLists.txt
        ├── include/
        │   └── wifi.h
        └── src/
            └── wifi.c
```

Pastikan komponen terdaftar oleh `idf_component_register()` dalam `components/wifi/CMakeLists.txt` dengan `REQUIRES esp_wifi esp_netif esp_event`, serta tambahkan `wifi` ke `REQUIRES` di `main/CMakeLists.txt`.

---

## Contoh pemakaian

### 1. Station (STA) sederhana

```c
#include <stdio.h>
#include "wifi.h"

void app_main(void)
{
    ESP_ERROR_CHECK(wifi_init());

    if (wifi_connect("NamaWiFi", "password123", 15000) == ESP_OK) {
        char ip[WIFI_IP_STR_LEN];
        wifi_get_ip(ip, sizeof(ip));
        printf("Terhubung! IP: %s\n", ip);
    } else {
        printf("Gagal terhubung\n");
    }
}
```

### 2. Station dengan IP statis dan konfigurasi lengkap

```c
wifi_sta_cfg_t cfg = WIFI_STA_CONFIG_DEFAULT("NamaWiFi", "password123");
cfg.hostname = "esp32-node";
cfg.max_retry = 5;
cfg.static_ip = (wifi_static_ip_t){
    .enabled = true,
    .ip = "192.168.1.50",
    .gateway = "192.168.1.1",
    .netmask = "255.255.255.0",
    .dns1 = "8.8.8.8",
};
ESP_ERROR_CHECK(wifi_connect_config(&cfg));
```

### 3. SoftAP (Access Point)

```c
ESP_ERROR_CHECK(wifi_init());
ESP_ERROR_CHECK(wifi_start_ap("ESP32-Setup", "12345678"));

char ap_ip[WIFI_IP_STR_LEN];
wifi_get_ap_ip(ap_ip, sizeof(ap_ip));
printf("AP aktif di %s\n", ap_ip);
```

### 4. Pemindaian jaringan (Scan)

```c
wifi_ap_info_t list[16];
size_t count = 0;
if (wifi_scan(list, 16, &count, 10000) == ESP_OK) {
    for (size_t i = 0; i < count; i++) {
        printf("%s (ch %u, %d dBm, %s)\n",
               list[i].ssid, list[i].channel,
               list[i].rssi, wifi_authmode_to_str(list[i].authmode));
    }
}
```

### 5. Event callback

```c
static void on_wifi_event(const wifi_evt_t *evt, void *user_data)
{
    switch (evt->id) {
    case WIFI_EVT_STA_GOT_IP:
        printf("Dapat IP: %s\n", evt->data.got_ip.ip);
        break;
    case WIFI_EVT_STA_DISCONNECTED:
        printf("Putus: %s\n", wifi_disconnect_reason_to_str(evt->data.disconnected.reason));
        break;
    case WIFI_EVT_AP_STA_CONNECTED:
        printf("Klien masuk ke AP\n");
        break;
    default:
        break;
    }
}

/* Di app_main: */
wifi_register_event_cb(on_wifi_event, NULL);
```

---

## Referensi API ringkas

| Fungsi | Keterangan |
| :--- | :--- |
| `wifi_init()` / `wifi_end()` | Inisialisasi / bersihkan driver Wi-Fi, NVS, netif, dan event loop |
| `wifi_connect()` / `wifi_connect_config()` | Hubungkan STA ke AP (singkat atau konfigurasi lengkap) |
| `wifi_disconnect()` / `wifi_wait_connected()` | Putuskan koneksi STA / tunggu hingga mendapat IP |
| `wifi_start_ap()` / `wifi_start_ap_config()` / `wifi_stop_ap()` | Aktifkan atau matikan mode SoftAP |
| `wifi_ap_get_stations()` | Ambil daftar klien yang terhubung ke SoftAP |
| `wifi_scan()` / `wifi_scan_async()` | Pindai jaringan sekitar (blocking / non-blocking) |
| `wifi_is_connected()` / `wifi_get_state()` / `wifi_get_mode()` | Cek status koneksi dan mode aktif |
| `wifi_get_ip()` / `wifi_get_ip_info()` / `wifi_get_ap_ip()` | Baca alamat IPv4 STA atau AP |
| `wifi_get_mac()` / `wifi_get_mac_str()` | Baca alamat MAC interface |
| `wifi_get_rssi()` / `wifi_get_ap_info()` | Baca RSSI dan detail AP yang terhubung |
| `wifi_set_hostname()` / `wifi_get_hostname()` | Atur atau baca hostname DHCP |
| `wifi_set_power_save()` / `wifi_set_tx_power()` / `wifi_get_tx_power()` | Atur mode hemat daya dan TX power (dBm) |
| `wifi_save_credentials()` / `wifi_load_credentials()` / `wifi_clear_credentials()` | Simpan, muat, atau hapus kredensial di NVS |
| `wifi_connect_saved()` | Muat kredensial dari NVS lalu hubungkan |
| `wifi_register_event_cb()` | Daftarkan callback untuk event Wi-Fi |
| `wifi_authmode_to_str()` / `wifi_disconnect_reason_to_str()` | Konversi enum ke string yang mudah dibaca |
