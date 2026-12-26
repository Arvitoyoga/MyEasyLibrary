# MyEasyLibrary

![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.x%20%7C%20v6.x-E7352C?style=flat-square&logo=espressif)
![Language](https://img.shields.io/badge/Language-C-00599C?style=flat-square&logo=c)
![Platform](https://img.shields.io/badge/Target-ESP32%20Series-000000?style=flat-square&logo=espressif)
![Status](https://img.shields.io/badge/Status-Active%20Development-2ea44f?style=flat-square)

Koleksi komponen/library **C murni** untuk **ESP-IDF** yang dirancang agar ringkas, mudah dipakai (bergaya praktis seperti Arduino), modular, dan siap langsung digunakan di berbagai project ESP32 tanpa bergantung pada Arduino core.

> Repository ini **terus diperbarui dan ditambah** dengan library-library baru seiring kebutuhan pengembangan.

---

## Daftar Library

| Komponen | Header | Deskripsi Singkat | Dokumentasi |
| :--- | :--- | :--- | :--- |
| **button** | `button.h` | Deteksi ketukan (*tap count*) dan tekan tahan (*hold*) berbasis GPIO dengan debounce, banyak listener per pin, serta callback di task internal. | [README](components/button/README.md) |
| **easy_arduino** | `easy_arduino.h` | API ala Arduino (`pinMode`, `digitalWrite`, `analogRead`, `analogWrite`, `tone`, `attachInterrupt`, `millis`, `delay`, dll.) murni di atas ESP-IDF. | [README](components/easy_arduino/README.md) |
| **gc9a01** | `gc9a01.h` | Driver TFT bulat IPS 240×240 GC9A01 via SPI DMA: grafis 2D, `draw_arc`/`draw_needle`, font 5×7, serta foto & animasi dari LittleFS. | [README](components/gc9a01/README.md) |
| **lora** | `lora.h` | Driver LoRa SX1276/77/78/79 (termasuk modul Ra-02) via SPI: TX/RX blocking & background callback, RSSI/SNR, CAD, dan parameter radio runtime. | [README](components/lora/README.md) |
| **oled_i2c** | `oled_i2c.h` | Driver layar OLED SSD1306 128×64 berbasis I2C (`driver/i2c_master.h`) dengan font 5×7 built-in, `oled_printf()`, dan gambar bitmap 1-bit. | [README](components/oled_i2c/README.md) |
| **ota** | `ota.h` | Update firmware Over-The-Air (Pull HTTP/HTTPS & Push Web/curl) lengkap dengan responder domain lokal `.local` (mDNS). | [README](components/ota/README.md) |
| **wifi** | `wifi.h` | Library Wi-Fi lengkap: STA, SoftAP, AP+STA, scan blocking/async, IP statis, penyimpanan kredensial NVS, manajemen daya, dan event callback. | [README](components/wifi/README.md) |

---

## Struktur Repository

```text
MyEasyLibrary/
├── CMakeLists.txt
├── README.md
├── main/
│   ├── CMakeLists.txt
│   └── main.c              # Contoh penggunaan library
└── components/
    ├── button/             # Library pembaca tombol (tap & hold)
    ├── easy_arduino/       # API ala Arduino untuk ESP-IDF
    ├── gc9a01/             # Driver TFT bulat 240x240 GC9A01 (SPI DMA)
    ├── lora/               # Library LoRa SX127x (SPI)
    ├── oled_i2c/           # Driver OLED SSD1306 (I2C)
    ├── ota/                # Library OTA & domain lokal (.local)
    └── wifi/               # Library Wi-Fi lengkap (STA / SoftAP / Scan / NVS)
```

---

## Cara Menggunakan

### Opsi 1 — Salin komponen yang dibutuhkan
Salin folder komponen yang ingin dipakai (misalnya `components/wifi` atau `components/easy_arduino`) ke dalam folder `components/` di project ESP-IDF Anda.

### Opsi 2 — Gunakan seluruh repository sebagai `EXTRA_COMPONENT_DIRS`
Tambahkan baris berikut di `CMakeLists.txt` utama project Anda:

```cmake
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "/path/ke/MyEasyLibrary/components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(my_project)
```

Lalu daftarkan komponen yang dipakai pada `main/CMakeLists.txt`:

```cmake
idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES button easy_arduino gc9a01 lora oled_i2c ota wifi
)
```

---

## Build & Flash

```bash
# Pilih target chip (contoh: esp32, esp32s2, esp32s3, esp32c3)
idf.py set-target esp32s2

# (Opsional) Konfigurasi project
idf.py menuconfig

# Build, flash, dan buka serial monitor
idf.py build flash monitor
```

> **Catatan untuk ESP32-S2 / ESP32-S3 (Native USB):**
> Jika memakai board tanpa chip USB-to-UART eksternal (seperti Wemos S2 Mini), aktifkan **USB CDC** agar port serial dan `idf.py monitor` terbaca pada mode normal:
> `idf.py menuconfig` → **Component config → ESP System Settings → Channel for console output → USB CDC**.

---

## Pengembangan Berkelanjutan

Library di repository ini akan terus ditambah dan disempurnakan (mulai dari driver sensor, komunikasi, penyimpanan, hingga utilitas sistem). Setiap komponen baru mengikuti standar yang sama:

- Struktur folder seragam (`CMakeLists.txt`, `README.md`, `include/`, `src/`)
- Kompatibel dengan **ESP-IDF v5.x dan v6.x**
- Dokumentasi dan contoh penggunaan langsung di masing-masing komponen
