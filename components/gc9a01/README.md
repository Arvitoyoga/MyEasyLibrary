# GC9A01 Round TFT Display Driver (SPI DMA) untuk ESP32

Driver layar TFT bulat IPS 240×240 (GC9A01) berbasis SPI DMA yang kompatibel dengan ESP-IDF 5.x dan 6.x.

Fitur utama:

- transfer SPI DMA cepat (default 40 MHz) dengan dukungan berbagi bus (`skip_bus_init`)
- kontrol panel: reset, rotasi 4 arah (`0°/90°/180°/270°`), inversi warna IPS, sleep/display on, dan backlight PWM
- primitif grafis 2D lengkap (garis, kotak, kotak tumpul, lingkaran, segitiga)
- fungsi khusus layar bulat: `gc9a01_draw_arc()` dan `gc9a01_draw_needle()`
- font ASCII 5×7 built-in dengan `gc9a01_print()` dan `gc9a01_printf()`
- tampilkan foto (`.bmp` 24-bit atau raw RGB565 `.bin`) dan animasi (`.anim` hasil konversi GIF) langsung dari **LittleFS** / VFS

---

## Struktur komponen

```text
components/
└── gc9a01/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── gc9a01.h
    └── src/
        └── gc9a01.c
```

Catatan: nama file source yang dipakai adalah `gc9a01.c`, sedangkan header utamanya adalah `gc9a01.h`.

---

## Wiring SPI

Semua pin ditentukan lewat makro `GC9A01_CONFIG_DEFAULT(mosi, sclk, cs, dc, rst, bl)`. Isi `GC9A01_PIN_UNUSED` (`-1`) jika pin `RST` atau `BL` tidak dipakai.

Contoh koneksi (sesuaikan nomor GPIO dengan board Anda):

```text
ESP32          Modul GC9A01 240x240
-----------------------------------
GPIO11  <-> SDA / MOSI
GPIO12  <-> SCL / SCLK
GPIO10  <-> CS
GPIO9   <-> DC
GPIO8   <-> RST
GPIO7   <-> BLK / BL
3.3V    <-> VCC
GND     <-> GND
```

---

## Contoh pemakaian

### 1. Teks & grafis dasar

```c
#include "gc9a01.h"

void app_main(void)
{
    gc9a01_config_t cfg = GC9A01_CONFIG_DEFAULT(11, 12, 10, 9, 8, 7);
    gc9a01_t *lcd;
    ESP_ERROR_CHECK(gc9a01_begin(&cfg, &lcd));

    gc9a01_fill_screen(lcd, GC9A01_BLACK);
    gc9a01_draw_arc(lcd, 120, 120, 110, 10, 0, 270, GC9A01_CYAN);

    gc9a01_set_text_color(lcd, GC9A01_WHITE, GC9A01_BLACK, true);
    gc9a01_set_text_size(lcd, 2);
    gc9a01_set_cursor(lcd, 48, 112);
    gc9a01_printf(lcd, "GC9A01 OK!");
}
```

### 2. Foto & animasi dari LittleFS

Setelah partisi LittleFS di-mount ke `/littlefs`:

```c
// Tampilkan foto BMP 24-bit langsung
gc9a01_draw_bmp_file(lcd, 0, 0, "/littlefs/foto.bmp");

// Atau tampilkan foto raw RGB565 (paling cepat)
gc9a01_draw_raw_file(lcd, 0, 0, 240, 240, "/littlefs/foto.bin");

// Putar animasi .anim (hasil konversi GIF) sebanyak 3 kali (0 = loop terus)
gc9a01_play_anim_file(lcd, 0, 0, "/littlefs/anim.anim", 3, NULL);
```

### 3. Konversi GIF / PNG / JPG ke `.anim` atau `.bin` (di PC)

```python
import struct
from PIL import Image, ImageSequence

def to_rgb565_be(img):
    img = img.convert("RGB").resize((240, 240))
    out = bytearray()
    for r, g, b in img.getdata():
        c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        out += struct.pack(">H", c)
    return out

# Contoh konversi GIF -> anim.anim
gif = Image.open("input.gif")
frames = [to_rgb565_be(f) for f in ImageSequence.Iterator(gif)]
delay_ms = gif.info.get("duration", 80)

with open("anim.anim", "wb") as f:
    f.write(struct.pack("<4sHHHH", b"GC9A", 240, 240, len(frames), delay_ms))
    for fr in frames:
        f.write(fr)
```

---

## Referensi API ringkas

| Fungsi | Keterangan |
| :--- | :--- |
| `gc9a01_begin()` / `gc9a01_end()` | Inisialisasi / bebaskan driver SPI DMA & panel |
| `gc9a01_reset()` / `gc9a01_set_rotation()` | Reset dan atur rotasi layar (`0..3`) |
| `gc9a01_invert_display()` / `gc9a01_display_on()` / `gc9a01_sleep()` | Kontrol inversi IPS, on/off layar, dan sleep |
| `gc9a01_set_backlight()` | Atur kecerahan backlight 0..100% via PWM |
| `gc9a01_fill_screen()` / `gc9a01_draw_pixel()` | Isi layar / gambar piksel |
| `gc9a01_draw_bitmap()` / `gc9a01_draw_bitmap_be()` | Kirim buffer gambar RGB565 lewat SPI DMA |
| `gc9a01_draw_line()` / `gc9a01_draw_rect()` / `gc9a01_fill_rect()` | Gambar garis & persegi panjang |
| `gc9a01_draw_circle()` / `gc9a01_fill_circle()` / `gc9a01_draw_triangle()` | Gambar lingkaran & segitiga |
| `gc9a01_draw_arc()` / `gc9a01_draw_needle()` | Gambar busur gauge & jarum penunjuk |
| `gc9a01_print()` / `gc9a01_printf()` | Cetak teks dengan font 5×7 built-in |
| `gc9a01_draw_raw_file()` / `gc9a01_draw_bmp_file()` | Tampilkan foto `.bin` atau `.bmp` dari LittleFS |
| `gc9a01_play_anim_file()` | Putar animasi `.anim` dari LittleFS |
