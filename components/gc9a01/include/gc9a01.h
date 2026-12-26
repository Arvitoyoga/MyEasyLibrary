/*
 * gc9a01.h - Driver layar TFT bulat IPS 240x240 GC9A01 berbasis SPI DMA
 *            untuk ESP-IDF (v5.x dan v6.x).
 *
 * Mendukung primitif grafis 2D, fungsi khusus layar bulat (arc & needle),
 * font ASCII built-in, kontrol backlight PWM, serta pembacaan foto (.bmp,
 * raw .bin) dan animasi (.anim hasil konversi GIF) langsung dari LittleFS/VFS.
 *
 * Cara pakai paling singkat:
 *
 *     gc9a01_config_t cfg = GC9A01_CONFIG_DEFAULT(PIN_MOSI, PIN_SCLK, PIN_CS, PIN_DC, PIN_RST, PIN_BL);
 *     gc9a01_t *lcd;
 *     ESP_ERROR_CHECK(gc9a01_begin(&cfg, &lcd));
 *
 *     gc9a01_fill_screen(lcd, GC9A01_BLACK);
 *     gc9a01_draw_circle(lcd, 120, 120, 100, GC9A01_CYAN);
 *     gc9a01_set_cursor(lcd, 60, 112);
 *     gc9a01_printf(lcd, "Halo GC9A01!");
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------ */
/*  Konstanta                                                               */
/* ------------------------------------------------------------------------ */

#define GC9A01_WIDTH         240
#define GC9A01_HEIGHT        240
#define GC9A01_PIN_UNUSED    (-1)

/* Warna dasar RGB565 */
#define GC9A01_BLACK         0x0000
#define GC9A01_NAVY          0x000F
#define GC9A01_DARKGREEN     0x03E0
#define GC9A01_DARKCYAN      0x03EF
#define GC9A01_MAROON        0x7800
#define GC9A01_PURPLE        0x780F
#define GC9A01_OLIVE         0x7BE0
#define GC9A01_LIGHTGRAY     0xC618
#define GC9A01_DARKGRAY      0x7BEF
#define GC9A01_BLUE          0x001F
#define GC9A01_GREEN         0x07E0
#define GC9A01_CYAN          0x07FF
#define GC9A01_RED           0xF800
#define GC9A01_MAGENTA       0xF81F
#define GC9A01_YELLOW        0xFFE0
#define GC9A01_WHITE         0xFFFF
#define GC9A01_ORANGE        0xFD20
#define GC9A01_PINK          0xF81F

/** Konversi RGB888 (0..255) ke format RGB565 16-bit. */
static inline uint16_t gc9a01_color565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* ------------------------------------------------------------------------ */
/*  Enum & Struct                                                           */
/* ------------------------------------------------------------------------ */

/** Orientasi layar. */
typedef enum {
    GC9A01_ROT_0   = 0,
    GC9A01_ROT_90  = 1,
    GC9A01_ROT_180 = 2,
    GC9A01_ROT_270 = 3,
} gc9a01_rotation_t;

/** Konfigurasi pin & bus SPI untuk GC9A01. */
typedef struct {
    spi_host_device_t spi_host;  /**< Default: SPI2_HOST                    */
    int mosi_pin;                /**< Pin MOSI / SDA                        */
    int sclk_pin;                /**< Pin SCLK / SCL                        */
    int cs_pin;                  /**< Pin Chip Select (CS)                  */
    int dc_pin;                  /**< Pin Data/Command (DC)                 */
    int rst_pin;                 /**< Pin Reset (-1 jika tidak dipakai)     */
    int bl_pin;                  /**< Pin Backlight (-1 jika tidak dipakai) */
    uint32_t clock_hz;           /**< Clock SPI (0 = default 40 MHz)        */
    bool skip_bus_init;          /**< true jika SPI bus sudah diinit lain   */
    gc9a01_rotation_t rotation;  /**< Orientasi awal (default ROT_0)        */
    bool invert_colors;          /**< Default true untuk panel IPS GC9A01   */
} gc9a01_config_t;

/** Konfigurasi default (SPI2_HOST, 40 MHz, IPS invert aktif). */
#define GC9A01_CONFIG_DEFAULT(_mosi, _sclk, _cs, _dc, _rst, _bl) { \
    .spi_host = SPI2_HOST,                                         \
    .mosi_pin = (_mosi),                                           \
    .sclk_pin = (_sclk),                                           \
    .cs_pin = (_cs),                                               \
    .dc_pin = (_dc),                                               \
    .rst_pin = (_rst),                                             \
    .bl_pin = (_bl),                                               \
    .clock_hz = 40000000,                                          \
    .skip_bus_init = false,                                        \
    .rotation = GC9A01_ROT_0,                                      \
    .invert_colors = true,                                         \
}

/** Header format file animasi `.anim` (little-endian). */
typedef struct __attribute__((packed)) {
    char magic[4];            /**< Harus "GC9A"                           */
    uint16_t width;           /**< Lebar frame (piksel)                   */
    uint16_t height;          /**< Tinggi frame (piksel)                  */
    uint16_t frame_count;     /**< Jumlah total frame                     */
    uint16_t frame_delay_ms;  /**< Jeda antar frame (ms)                  */
} gc9a01_anim_header_t;

/** Handle instance GC9A01. */
typedef struct gc9a01_dev gc9a01_t;

/* ------------------------------------------------------------------------ */
/*  Inisialisasi & Kontrol Panel                                            */
/* ------------------------------------------------------------------------ */

/** Inisialisasi SPI, GPIO, panel GC9A01, dan backlight. */
esp_err_t gc9a01_begin(const gc9a01_config_t *cfg, gc9a01_t **out_lcd);

/** Hapus device SPI, bebaskan buffer DMA, dan bersihkan resource. */
esp_err_t gc9a01_end(gc9a01_t *lcd);

/** Reset hardware (jika rst_pin >= 0) atau software reset. */
esp_err_t gc9a01_reset(gc9a01_t *lcd);

/** Atur orientasi layar (0, 90, 180, 270 derajat). */
esp_err_t gc9a01_set_rotation(gc9a01_t *lcd, gc9a01_rotation_t rotation);

/** Aktifkan atau matikan inversi warna IPS. */
esp_err_t gc9a01_invert_display(gc9a01_t *lcd, bool invert);

/** Nyalakan atau matikan tampilan layar (DISPON / DISPOFF). */
esp_err_t gc9a01_display_on(gc9a01_t *lcd, bool on);

/** Masuk atau keluar dari mode sleep hemat daya (SLPIN / SLPOUT). */
esp_err_t gc9a01_sleep(gc9a01_t *lcd, bool sleep);

/** Atur kecerahan backlight 0..100% (jika bl_pin dikonfigurasi). */
esp_err_t gc9a01_set_backlight(gc9a01_t *lcd, uint8_t percent);

/* ------------------------------------------------------------------------ */
/*  Piksel & Transfer Bitmap                                                */
/* ------------------------------------------------------------------------ */

/** Isi seluruh layar 240x240 dengan satu warna RGB565. */
esp_err_t gc9a01_fill_screen(gc9a01_t *lcd, uint16_t color);

/** Gambar satu piksel di koordinat (x, y). */
esp_err_t gc9a01_draw_pixel(gc9a01_t *lcd, int16_t x, int16_t y, uint16_t color);

/**
 * @brief Kirim bitmap RGB565 (format native host, di-byte-swap otomatis untuk SPI).
 */
esp_err_t gc9a01_draw_bitmap(gc9a01_t *lcd, int16_t x, int16_t y,
                             int16_t w, int16_t h, const uint16_t *rgb565);

/**
 * @brief Kirim bitmap RGB565 yang sudah dalam urutan byte big-endian (siap SPI).
 */
esp_err_t gc9a01_draw_bitmap_be(gc9a01_t *lcd, int16_t x, int16_t y,
                                int16_t w, int16_t h, const uint16_t *rgb565_be);

/* ------------------------------------------------------------------------ */
/*  Primitif Grafis 2D                                                      */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_draw_hline(gc9a01_t *lcd, int16_t x, int16_t y, int16_t w, uint16_t color);
esp_err_t gc9a01_draw_vline(gc9a01_t *lcd, int16_t x, int16_t y, int16_t h, uint16_t color);
esp_err_t gc9a01_draw_line(gc9a01_t *lcd, int16_t x0, int16_t y0,
                           int16_t x1, int16_t y1, uint16_t color);

esp_err_t gc9a01_draw_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                           int16_t w, int16_t h, uint16_t color);
esp_err_t gc9a01_fill_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                           int16_t w, int16_t h, uint16_t color);

esp_err_t gc9a01_draw_round_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                                 int16_t w, int16_t h, int16_t r, uint16_t color);
esp_err_t gc9a01_fill_round_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                                 int16_t w, int16_t h, int16_t r, uint16_t color);

esp_err_t gc9a01_draw_circle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r, uint16_t color);
esp_err_t gc9a01_fill_circle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r, uint16_t color);

esp_err_t gc9a01_draw_triangle(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t x1, int16_t y1,
                               int16_t x2, int16_t y2, uint16_t color);
esp_err_t gc9a01_fill_triangle(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t x1, int16_t y1,
                               int16_t x2, int16_t y2, uint16_t color);

/* ------------------------------------------------------------------------ */
/*  Fungsi Khusus Layar Bulat                                               */
/* ------------------------------------------------------------------------ */

/**
 * @brief Gambar busur/ring melingkar (0 derajat = jam 12, searah jarum jam).
 */
esp_err_t gc9a01_draw_arc(gc9a01_t *lcd, int16_t cx, int16_t cy,
                          int16_t r, int16_t thickness,
                          int16_t start_deg, int16_t end_deg, uint16_t color);

/**
 * @brief Gambar jarum penunjuk sudut (0 derajat = jam 12, searah jarum jam).
 */
esp_err_t gc9a01_draw_needle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r_inner, int16_t r_outer,
                             float angle_deg, uint16_t color);

/* ------------------------------------------------------------------------ */
/*  Teks & Font (5x7 built-in)                                              */
/* ------------------------------------------------------------------------ */

void gc9a01_set_cursor(gc9a01_t *lcd, int16_t x, int16_t y);
void gc9a01_set_text_color(gc9a01_t *lcd, uint16_t fg, uint16_t bg, bool transparent_bg);
void gc9a01_set_text_size(gc9a01_t *lcd, uint8_t size);

esp_err_t gc9a01_draw_char(gc9a01_t *lcd, int16_t x, int16_t y, char c,
                           uint16_t fg, uint16_t bg, bool transparent_bg, uint8_t size);
esp_err_t gc9a01_print(gc9a01_t *lcd, const char *str);
esp_err_t gc9a01_printf(gc9a01_t *lcd, const char *fmt, ...);

/** Hitung lebar dan tinggi (piksel) dari string dengan ukuran teks saat ini. */
void gc9a01_get_text_size(gc9a01_t *lcd, const char *str, int16_t *out_w, int16_t *out_h);

/* ------------------------------------------------------------------------ */
/*  Foto & Animasi dari LittleFS / VFS                                      */
/* ------------------------------------------------------------------------ */

/**
 * @brief Tampilkan file gambar raw RGB565 (big-endian) dari LittleFS/VFS.
 * Contoh path: "/littlefs/logo.bin".
 */
esp_err_t gc9a01_draw_raw_file(gc9a01_t *lcd, int16_t x, int16_t y,
                               int16_t w, int16_t h, const char *path);

/**
 * @brief Tampilkan file gambar BMP 24-bit tanpa kompresi dari LittleFS/VFS.
 * Contoh path: "/littlefs/foto.bmp".
 */
esp_err_t gc9a01_draw_bmp_file(gc9a01_t *lcd, int16_t x, int16_t y, const char *path);

/**
 * @brief Putar file animasi `.anim` (hasil konversi GIF) dari LittleFS/VFS.
 * @param loops     Jumlah pengulangan (0 = putar terus hingga stop_flag true).
 * @param stop_flag Pointer opsional untuk menghentikan animasi dari task lain (boleh NULL).
 */
esp_err_t gc9a01_play_anim_file(gc9a01_t *lcd, int16_t x, int16_t y,
                                const char *path, uint32_t loops,
                                volatile bool *stop_flag);

#ifdef __cplusplus
}
#endif
