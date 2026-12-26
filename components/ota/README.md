# OTA & Domain Lokal (.local) Library untuk ESP32

Library **Over-The-Air (OTA)** dan responder **mDNS (`.local`)** untuk ESP32 yang kompatibel dengan ESP-IDF 5.x dan 6.x, dirancang untuk bekerja langsung bersama komponen `wifi`.

Fitur utama:

- **Mode Push (HTTP Server + Web UI)**: upload `.bin` langsung dari browser (`http://esp32.local/`) atau dari terminal VS Code dengan `curl`
- **Mode Pull (HTTP/HTTPS)**: unduh firmware dari URL secara blocking (`ota_pull()`) atau di background (`ota_pull_async()`)
- **Domain Lokal (`.local`)**: responder mDNS ringan built-in (tanpa dependensi eksternal) sehingga ESP32 bisa diakses lewat `http://<domain>.local` baik di mode Wi-Fi STA maupun SoftAP
- **Callback Progres & Rollback**: pantau progres upload/download dan validasi firmware baru (`ota_mark_valid()`, `ota_rollback()`)

---

## Struktur komponen

```text
components/
└── ota/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── ota.h
    └── src/
        └── ota.c
```

Catatan: nama file source yang dipakai adalah `ota.c`, sedangkan header utamanya adalah `ota.h`.

---

## Konfigurasi Wajib di `menuconfig`

Sebelum memakai OTA, atur partisi OTA pada project ESP-IDF Anda:

1. Buka `idf.py menuconfig` → **Partition Table** → **Partition Table** → pilih **`Factory app, two OTA definitions`** (atau **`Two OTA definitions`**).
2. *(Opsional, disarankan)* **Bootloader config** → aktifkan **`Enable app rollback support`**.
3. *(Khusus `ota_pull` dengan URL `http://` polos)* **Component config → ESP HTTPS OTA** → aktifkan **`Allow HTTP for OTA`**.

---

## Contoh pemakaian

### 1. Mode Push + Domain `esp32.local` (bersama `wifi.h`)

```c
#include "wifi.h"
#include "ota.h"

void app_main(void)
{
    ESP_ERROR_CHECK(wifi_init());
    ESP_ERROR_CHECK(wifi_connect("NamaWiFi", "password123", WIFI_WAIT_FOREVER));

    ota_server_cfg_t cfg = OTA_SERVER_CONFIG_DEFAULT("esp32");
    ota_handle_t srv;
    ESP_ERROR_CHECK(ota_server_start(&cfg, &srv));
    ota_mark_valid();
}
```

Upload firmware dari terminal VS Code setelah build:

```bash
curl -X POST --data-binary @build/MyEasyLibrary.bin http://esp32.local/ota
```

Atau buka **`http://esp32.local/`** di browser untuk upload lewat tampilan web.

### 2. Mode Pull (ESP32 mengambil `.bin` dari server PC)

```c
ota_pull_cfg_t cfg = OTA_PULL_CONFIG_DEFAULT();
ESP_ERROR_CHECK(ota_pull("http://192.168.1.10:8000/MyEasyLibrary.bin", &cfg));
```

---

## Referensi API ringkas

| Fungsi | Keterangan |
| :--- | :--- |
| `ota_server_start()` / `ota_server_stop()` | Jalankan/hentikan HTTP OTA server (`/` web UI, `/ota` upload, `/info` JSON) |
| `ota_pull()` / `ota_pull_async()` | Unduh & flash firmware dari URL HTTP/HTTPS (blocking / background) |
| `ota_start_domain()` / `ota_stop_domain()` | Aktifkan/matikan domain lokal `<hostname>.local` (mDNS) |
| `ota_mark_valid()` / `ota_rollback()` | Validasi firmware baru atau rollback ke partisi sebelumnya |
| `ota_get_running_info()` | Baca nama project, versi, tanggal build, dan partisi aktif |
| `ota_enable_web_serial()` | Aktifkan/matikan Serial Monitor via Wi-Fi di UI Web (`/logs`) |
