# OLED SSD1306 Driver (I2C) untuk ESP32

Driver untuk layar OLED SSD1306 128x64 berbasis I2C yang kompatibel dengan ESP-IDF 6.x.

Fitur utama:

- inisialisasi I2C otomatis
- kontrol cursor berbasis piksel
- menulis teks dengan font 5x7 built-in
- fungsi `oled_printf()` untuk format teks
- clear layar
- draw bitmap 1-bit
- dukungan pin SDA/SCL yang bisa disesuaikan di source code

---

## Struktur komponen

```text
components/
└── oled/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── oled.h
    └── src/
        └── oled_i2c.c
```

Catatan: nama file source yang dipakai adalah `oled_i2c.c`, sedangkan header utamanya adalah `oled.h`.

---

## Instalasi

Letakkan folder `oled` di dalam folder `components/` project ESP-IDF Anda.

Contoh struktur project:

```text
my_project/
├── CMakeLists.txt
├── main/
│   └── main.c
└── components/
    └── oled/
        ├── CMakeLists.txt
        ├── include/
        │   └── oled.h
        └── src/
            └── oled_i2c.c
```

Pastikan komponen terdaftar oleh `idf_component_register()` dalam `components/oled/CMakeLists.txt`.

---

## Wiring I2C

Peta pin default yang dipakai driver:

- SDA = GPIO 21
- SCL = GPIO 22
- alamat I2C OLED = `0x3C`

Koneksi umum:

```text
ESP32        OLED SSD1306
--------------------------
GPIO21  <-> SDA
GPIO22  <-> SCL
GND     <-> GND
3.3V    <-> VCC
```

> Gunakan power 3.3V untuk OLED yang kompatibel, dan pastikan ground terhubung dengan benar.

---

## API

Header utama:

```c
#include "oled.h"
```

### Fungsi yang tersedia

```c
void oled_init(void);
void oled_clear(void);
void oled_set_cursor(uint8_t x, uint8_t y);
void oled_print(const char *str);
void oled_printf(uint8_t x, uint8_t y, const char *fmt, ...);
void oled_draw_bitmap(const uint8_t *bitmap, uint8_t w, uint8_t h);
```

### Penjelasan

#### `oled_init()`
Menginisialisasi bus I2C, menambahkan device OLED, melakukan probe ke alamat `0x3C`, lalu mengkonfigurasi SSD1306.

#### `oled_clear()`
Membersihkan seluruh layar dan mengembalikan kursor ke posisi `(0,0)`.

#### `oled_set_cursor(x, y)`
Mengatur posisi kursor.

- `x` = kolom piksel, 0..127
- `y` = halaman, 0..7

#### `oled_print(const char *str)`
Mencetak teks mulai dari posisi kursor sekarang.

Karakter yang didukung:

- angka `0-9`
- huruf `A-Z` dan `a-z`
- spasi
- `.`, `:`, `-`, `/`, `%`

#### `oled_printf(x, y, fmt, ...)`
Mencetak string berformat pada posisi tertentu dan mengisi sisa baris dengan spasi.

#### `oled_draw_bitmap(bitmap, w, h)`
Menggambar bitmap 1-bit.

- `bitmap`: buffer piksel
- `w`: lebar piksel
- `h`: tinggi piksel, kelipatan 8

---

## Contoh penggunaan

```c
#include <stdio.h>
#include "oled.h"

void app_main(void)
{
    oled_init();
    oled_clear();

    oled_printf(0, 0, "Hello ESP32");
    oled_printf(0, 2, "Temp: %.1f C", 32.5f);
    oled_print("ABC 123");
}
```

Contoh lain dengan cursor manual:

```c
#include "oled.h"

void app_main(void)
{
    oled_init();
    oled_clear();

    oled_set_cursor(0, 0);
    oled_print("STATUS");

    oled_set_cursor(0, 4);
    oled_print("READY");
}
```

---

## Catatan implementasi

Driver ini membangun data ke buffer agar satu baris ditulis dalam satu transaksi I2C, sehingga lebih efisien dibanding mengirim tiap karakter satu per satu.

Beberapa aspek penting:

- `oled_write()` mengirim data ke OLED dengan control byte `0x40` untuk data layar.
- `oled_cmd()` dipakai untuk mengirim instruksi SSD1306.
- Driver memeriksa apakah OLED hadir di alamat `0x3C` dengan `i2c_master_probe()`.
- Jika perangkat tidak terdeteksi, driver akan log warning dan menonaktifkan device.

---

## Parameter yang bisa disesuaikan

Di file `src/oled_i2c.c` terdapat definisi berikut:

```c
#define I2C_PORT  I2C_NUM_0
#define SDA_PIN   21
#define SCL_PIN   22
#define OLED_ADDR 0x3C
```

Anda bisa mengubah nilai-nilai ini sesuai rencana hardware Anda.

---

## Troubleshooting

### Layar blank / tidak muncul
- Cek koneksi SDA dan SCL
- Pastikan VCC dan GND benar
- Cek alamat I2C apakah benar `0x3C`
- Pastikan pin GPIO tidak bentrok dengan pin lain

### Teks tidak muncul atau berantakan
- Pastikan `oled_init()` dipanggil sebelum fungsi lain
- Pastikan pins SDA/SCL sesuai board yang dipakai
- Cek log serial untuk pesan warning dari driver

### Sinyal I2C tidak stabil
- Gunakan pull-up resistor yang sesuai pada SDA/SCL
- Gunakan kabel pendek jika rangkaian padat

---

## Ringkasan cepat

```c
oled_init();
oled_clear();
oled_printf(0, 0, "ESP32");
oled_printf(0, 2, "OK");
```
