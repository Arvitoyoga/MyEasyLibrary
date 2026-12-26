/*
 * gc9a01.c - Driver layar TFT bulat IPS 240x240 GC9A01 untuk ESP-IDF (v5.x dan v6.x).
 */
#include "gc9a01.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "gc9a01";

/* ------------------------------------------------------------------------ */
/*  Konstanta register & buffer                                             */
/* ------------------------------------------------------------------------ */

#define CMD_SWRESET      0x01
#define CMD_SLPIN        0x10
#define CMD_SLPOUT       0x11
#define CMD_INVOFF       0x20
#define CMD_INVON        0x21
#define CMD_DISPOFF      0x28
#define CMD_DISPON       0x29
#define CMD_CASET        0x2A
#define CMD_RASET        0x2B
#define CMD_RAMWR        0x2C
#define CMD_MADCTL       0x36
#define CMD_COLMOD       0x3A

#define MADCTL_MY        0x80
#define MADCTL_MX        0x40
#define MADCTL_MV        0x20
#define MADCTL_BGR       0x08

#define DMA_BUF_LINES    16
#define DMA_BUF_PIXELS   (GC9A01_WIDTH * DMA_BUF_LINES)
#define DMA_BUF_BYTES    (DMA_BUF_PIXELS * sizeof(uint16_t))

#define BL_LEDC_MODE     LEDC_LOW_SPEED_MODE
#define BL_LEDC_TIMER    LEDC_TIMER_3
#define BL_LEDC_CHANNEL  LEDC_CHANNEL_7

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

struct gc9a01_dev {
    spi_host_device_t spi_host;
    spi_device_handle_t spi;
    bool owns_bus;
    int dc_pin;
    int rst_pin;
    int bl_pin;
    uint16_t *dma_buf;
    SemaphoreHandle_t lock;

    /* State tampilan & teks */
    gc9a01_rotation_t rotation;
    int16_t cursor_x;
    int16_t cursor_y;
    uint16_t text_fg;
    uint16_t text_bg;
    bool text_transparent;
    uint8_t text_size;
};

/* ------------------------------------------------------------------------ */
/*  Font 5x7 ASCII (0x20..0x7E)                                             */
/* ------------------------------------------------------------------------ */

static const uint8_t s_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* ! */
    {0x00,0x07,0x00,0x07,0x00}, /* " */
    {0x14,0x7F,0x14,0x7F,0x14}, /* # */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* $ */
    {0x23,0x13,0x08,0x64,0x62}, /* % */
    {0x36,0x49,0x55,0x22,0x50}, /* & */
    {0x00,0x05,0x03,0x00,0x00}, /* ' */
    {0x00,0x1C,0x22,0x41,0x00}, /* ( */
    {0x00,0x41,0x22,0x1C,0x00}, /* ) */
    {0x14,0x08,0x3E,0x08,0x14}, /* * */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x50,0x30,0x00,0x00}, /* , */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
    {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
    {0x42,0x61,0x51,0x49,0x46}, /* 2 */
    {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
    {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
    {0x27,0x45,0x45,0x45,0x39}, /* 5 */
    {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
    {0x01,0x71,0x09,0x05,0x03}, /* 7 */
    {0x36,0x49,0x49,0x49,0x36}, /* 8 */
    {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x56,0x36,0x00,0x00}, /* ; */
    {0x08,0x14,0x22,0x41,0x00}, /* < */
    {0x14,0x14,0x14,0x14,0x14}, /* = */
    {0x00,0x41,0x22,0x14,0x08}, /* > */
    {0x02,0x01,0x51,0x09,0x06}, /* ? */
    {0x32,0x49,0x79,0x41,0x3E}, /* @ */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x09,0x01}, /* F */
    {0x3E,0x41,0x49,0x49,0x7A}, /* G */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x3F,0x40,0x38,0x40,0x3F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x07,0x08,0x70,0x08,0x07}, /* Y */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
    {0x00,0x7F,0x41,0x41,0x00}, /* [ */
    {0x02,0x04,0x08,0x10,0x20}, /* \ */
    {0x00,0x41,0x41,0x7F,0x00}, /* ] */
    {0x04,0x02,0x01,0x02,0x04}, /* ^ */
    {0x40,0x40,0x40,0x40,0x40}, /* _ */
    {0x00,0x01,0x02,0x04,0x00}, /* ` */
    {0x20,0x54,0x54,0x54,0x78}, /* a */
    {0x7F,0x48,0x44,0x44,0x38}, /* b */
    {0x38,0x44,0x44,0x44,0x20}, /* c */
    {0x38,0x44,0x44,0x48,0x7F}, /* d */
    {0x38,0x54,0x54,0x54,0x18}, /* e */
    {0x08,0x7E,0x09,0x01,0x02}, /* f */
    {0x0C,0x52,0x52,0x52,0x3E}, /* g */
    {0x7F,0x08,0x04,0x04,0x78}, /* h */
    {0x00,0x44,0x7D,0x40,0x00}, /* i */
    {0x20,0x40,0x44,0x3D,0x00}, /* j */
    {0x7F,0x10,0x28,0x44,0x00}, /* k */
    {0x00,0x41,0x7F,0x40,0x00}, /* l */
    {0x7C,0x04,0x18,0x04,0x78}, /* m */
    {0x7C,0x08,0x04,0x04,0x78}, /* n */
    {0x38,0x44,0x44,0x44,0x38}, /* o */
    {0x7C,0x14,0x14,0x14,0x08}, /* p */
    {0x08,0x14,0x14,0x18,0x7C}, /* q */
    {0x7C,0x08,0x04,0x04,0x08}, /* r */
    {0x48,0x54,0x54,0x54,0x20}, /* s */
    {0x04,0x3F,0x44,0x40,0x20}, /* t */
    {0x3C,0x40,0x40,0x20,0x7C}, /* u */
    {0x1C,0x20,0x40,0x20,0x1C}, /* v */
    {0x3C,0x40,0x30,0x40,0x3C}, /* w */
    {0x44,0x28,0x10,0x28,0x44}, /* x */
    {0x0C,0x50,0x50,0x50,0x3C}, /* y */
    {0x44,0x64,0x54,0x4C,0x44}, /* z */
    {0x00,0x08,0x36,0x41,0x00}, /* { */
    {0x00,0x00,0x7F,0x00,0x00}, /* | */
    {0x00,0x41,0x36,0x08,0x00}, /* } */
    {0x10,0x08,0x08,0x10,0x08}, /* ~ */
};

/* ------------------------------------------------------------------------ */
/*  Helper SPI & register rendah                                            */
/* ------------------------------------------------------------------------ */

static inline uint16_t swap16(uint16_t c)
{
    return (uint16_t)((c >> 8) | (c << 8));
}

static esp_err_t write_cmd(gc9a01_t *lcd, uint8_t cmd)
{
    gpio_set_level(lcd->dc_pin, 0);
    spi_transaction_t t = {
        .length = 8,
        .tx_buffer = &cmd,
    };
    return spi_device_polling_transmit(lcd->spi, &t);
}

static esp_err_t write_data(gc9a01_t *lcd, const void *data, size_t len)
{
    if (len == 0) {
        return ESP_OK;
    }
    gpio_set_level(lcd->dc_pin, 1);
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };
    return spi_device_polling_transmit(lcd->spi, &t);
}

static esp_err_t write_cmd_data(gc9a01_t *lcd, uint8_t cmd, const uint8_t *data, size_t len)
{
    esp_err_t err = write_cmd(lcd, cmd);
    if (err == ESP_OK && len > 0) {
        err = write_data(lcd, data, len);
    }
    return err;
}

static esp_err_t write_cmd_u8(gc9a01_t *lcd, uint8_t cmd, uint8_t val)
{
    return write_cmd_data(lcd, cmd, &val, 1);
}

static esp_err_t set_window(gc9a01_t *lcd, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t caset[4] = { (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFF),
                         (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF) };
    uint8_t raset[4] = { (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF),
                         (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF) };

    ESP_RETURN_ON_ERROR(write_cmd_data(lcd, CMD_CASET, caset, 4), TAG, "CASET gagal");
    ESP_RETURN_ON_ERROR(write_cmd_data(lcd, CMD_RASET, raset, 4), TAG, "RASET gagal");
    return write_cmd(lcd, CMD_RAMWR);
}

static esp_err_t send_init_sequence(gc9a01_t *lcd)
{
    static const struct {
        uint8_t cmd;
        uint8_t len;
        uint8_t data[16];
    } init_cmds[] = {
        {0xEF, 0, {0}},
        {0xEB, 1, {0x14}},
        {0xFE, 0, {0}},
        {0xEF, 0, {0}},
        {0xEB, 1, {0x14}},
        {0x84, 1, {0x40}},
        {0x85, 1, {0xFF}},
        {0x86, 1, {0xFF}},
        {0x87, 1, {0xFF}},
        {0x88, 1, {0x0A}},
        {0x89, 1, {0x21}},
        {0x8A, 1, {0x00}},
        {0x8B, 1, {0x80}},
        {0x8C, 1, {0x01}},
        {0x8D, 1, {0x01}},
        {0x8E, 1, {0xFF}},
        {0x8F, 1, {0xFF}},
        {0xB6, 2, {0x00, 0x20}},
        {CMD_COLMOD, 1, {0x05}}, /* RGB565 16-bit */
        {0x90, 4, {0x08, 0x08, 0x08, 0x08}},
        {0xBD, 1, {0x06}},
        {0xBC, 1, {0x00}},
        {0xFF, 3, {0x60, 0x01, 0x04}},
        {0xC3, 1, {0x13}},
        {0xC4, 1, {0x13}},
        {0xC9, 1, {0x22}},
        {0xBE, 1, {0x11}},
        {0xE1, 2, {0x10, 0x0E}},
        {0xDF, 3, {0x21, 0x0C, 0x02}},
        {0xF0, 6, {0x45, 0x09, 0x08, 0x08, 0x26, 0x2A}},
        {0xF1, 6, {0x43, 0x70, 0x72, 0x36, 0x37, 0x6F}},
        {0xF2, 6, {0x45, 0x09, 0x08, 0x08, 0x26, 0x2A}},
        {0xF3, 6, {0x43, 0x70, 0x72, 0x36, 0x37, 0x6F}},
        {0xED, 2, {0x1B, 0x0B}},
        {0xAE, 1, {0x77}},
        {0xCD, 1, {0x63}},
        {0x70, 9, {0x07, 0x07, 0x04, 0x0E, 0x0F, 0x09, 0x07, 0x08, 0x03}},
        {0xE8, 1, {0x34}},
        {0x62, 12, {0x18, 0x0D, 0x71, 0xED, 0x70, 0x70, 0x18, 0x0F, 0x71, 0xEF, 0x70, 0x70}},
        {0x63, 12, {0x18, 0x11, 0x71, 0xF1, 0x70, 0x70, 0x18, 0x13, 0x71, 0xF3, 0x70, 0x70}},
        {0x64, 7, {0x28, 0x29, 0xF1, 0x01, 0xF1, 0x00, 0x07}},
        {0x66, 10, {0x3C, 0x00, 0xCD, 0x67, 0x45, 0x45, 0x10, 0x00, 0x00, 0x00}},
        {0x67, 10, {0x00, 0x3C, 0x00, 0x00, 0x00, 0x01, 0x54, 0x10, 0x32, 0x98}},
        {0x74, 7, {0x10, 0x85, 0x80, 0x00, 0x00, 0x4E, 0x00}},
        {0x98, 2, {0x3E, 0x07}},
        {0x35, 0, {0}},
    };

    for (size_t i = 0; i < sizeof(init_cmds) / sizeof(init_cmds[0]); i++) {
        ESP_RETURN_ON_ERROR(
            write_cmd_data(lcd, init_cmds[i].cmd, init_cmds[i].data, init_cmds[i].len),
            TAG, "gagal kirim init cmd 0x%02X", init_cmds[i].cmd);
    }

    ESP_RETURN_ON_ERROR(write_cmd(lcd, CMD_SLPOUT), TAG, "SLPOUT gagal");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(write_cmd(lcd, CMD_DISPON), TAG, "DISPON gagal");
    vTaskDelay(pdMS_TO_TICKS(20));
    return ESP_OK;
}

static esp_err_t fill_rect_unlocked(gc9a01_t *lcd, int16_t x, int16_t y,
                                    int16_t w, int16_t h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return ESP_OK;
    }
    if (x >= GC9A01_WIDTH || y >= GC9A01_HEIGHT || x + w <= 0 || y + h <= 0) {
        return ESP_OK;
    }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > GC9A01_WIDTH)  { w = GC9A01_WIDTH - x; }
    if (y + h > GC9A01_HEIGHT) { h = GC9A01_HEIGHT - y; }

    ESP_RETURN_ON_ERROR(
        set_window(lcd, (uint16_t)x, (uint16_t)y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1)),
        TAG, "set_window gagal");

    uint16_t be = swap16(color);
    size_t total = (size_t)w * (size_t)h;
    size_t fill_n = (total < DMA_BUF_PIXELS) ? total : DMA_BUF_PIXELS;
    for (size_t i = 0; i < fill_n; i++) {
        lcd->dma_buf[i] = be;
    }

    while (total > 0) {
        size_t chunk = (total < DMA_BUF_PIXELS) ? total : DMA_BUF_PIXELS;
        ESP_RETURN_ON_ERROR(write_data(lcd, lcd->dma_buf, chunk * sizeof(uint16_t)), TAG, "kirim piksel gagal");
        total -= chunk;
    }
    return ESP_OK;
}

static esp_err_t draw_pixel_unlocked(gc9a01_t *lcd, int16_t x, int16_t y, uint16_t color)
{
    if (x < 0 || x >= GC9A01_WIDTH || y < 0 || y >= GC9A01_HEIGHT) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(set_window(lcd, (uint16_t)x, (uint16_t)y, (uint16_t)x, (uint16_t)y), TAG, "set_window");
    uint16_t be = swap16(color);
    return write_data(lcd, &be, sizeof(be));
}

/* ------------------------------------------------------------------------ */
/*  Inisialisasi & Kontrol Panel                                            */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_begin(const gc9a01_config_t *cfg, gc9a01_t **out_lcd)
{
    if (cfg == NULL || out_lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->mosi_pin < 0 || cfg->sclk_pin < 0 || cfg->cs_pin < 0 || cfg->dc_pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    gc9a01_t *lcd = calloc(1, sizeof(gc9a01_t));
    if (lcd == NULL) {
        return ESP_ERR_NO_MEM;
    }

    lcd->spi_host = cfg->spi_host;
    lcd->dc_pin = cfg->dc_pin;
    lcd->rst_pin = cfg->rst_pin;
    lcd->bl_pin = cfg->bl_pin;
    lcd->text_fg = GC9A01_WHITE;
    lcd->text_bg = GC9A01_BLACK;
    lcd->text_transparent = true;
    lcd->text_size = 1;

    lcd->lock = xSemaphoreCreateMutex();
    lcd->dma_buf = heap_caps_malloc(DMA_BUF_BYTES, MALLOC_CAP_DMA);
    if (lcd->lock == NULL || lcd->dma_buf == NULL) {
        gc9a01_end(lcd);
        return ESP_ERR_NO_MEM;
    }

    gpio_config_t dc_cfg = {
        .pin_bit_mask = (1ULL << cfg->dc_pin),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&dc_cfg), TAG, "gagal config DC");

    if (cfg->rst_pin >= 0) {
        gpio_config_t rst_cfg = {
            .pin_bit_mask = (1ULL << cfg->rst_pin),
            .mode = GPIO_MODE_OUTPUT,
        };
        ESP_RETURN_ON_ERROR(gpio_config(&rst_cfg), TAG, "gagal config RST");
        gpio_set_level(cfg->rst_pin, 1);
    }

    if (!cfg->skip_bus_init) {
        spi_bus_config_t bus_cfg = {
            .mosi_io_num = cfg->mosi_pin,
            .miso_io_num = -1,
            .sclk_io_num = cfg->sclk_pin,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = DMA_BUF_BYTES,
        };
        esp_err_t err = spi_bus_initialize(cfg->spi_host, &bus_cfg, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) {
            gc9a01_end(lcd);
            return err;
        }
        lcd->owns_bus = true;
    }

    spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = (cfg->clock_hz > 0) ? (int)cfg->clock_hz : 40000000,
        .mode = 0,
        .spics_io_num = cfg->cs_pin,
        .queue_size = 4,
    };
    esp_err_t err = spi_bus_add_device(cfg->spi_host, &dev_cfg, &lcd->spi);
    if (err != ESP_OK) {
        gc9a01_end(lcd);
        return err;
    }

    if (cfg->bl_pin >= 0) {
        ledc_timer_config_t t_cfg = {
            .speed_mode = BL_LEDC_MODE,
            .duty_resolution = LEDC_TIMER_8_BIT,
            .timer_num = BL_LEDC_TIMER,
            .freq_hz = 5000,
            .clk_cfg = LEDC_AUTO_CLK,
        };
        ledc_timer_config(&t_cfg);

        ledc_channel_config_t c_cfg = {
            .gpio_num = cfg->bl_pin,
            .speed_mode = BL_LEDC_MODE,
            .channel = BL_LEDC_CHANNEL,
            .timer_sel = BL_LEDC_TIMER,
            .duty = 255,
            .hpoint = 0,
        };
        ledc_channel_config(&c_cfg);
    }

    ESP_RETURN_ON_ERROR(gc9a01_reset(lcd), TAG, "reset gagal");
    ESP_RETURN_ON_ERROR(send_init_sequence(lcd), TAG, "init sequence gagal");
    ESP_RETURN_ON_ERROR(gc9a01_set_rotation(lcd, cfg->rotation), TAG, "rotasi gagal");
    ESP_RETURN_ON_ERROR(gc9a01_invert_display(lcd, cfg->invert_colors), TAG, "invert gagal");

    *out_lcd = lcd;
    ESP_LOGI(TAG, "GC9A01 240x240 siap");
    return ESP_OK;
}

esp_err_t gc9a01_end(gc9a01_t *lcd)
{
    if (lcd == NULL) {
        return ESP_OK;
    }
    if (lcd->spi != NULL) {
        spi_bus_remove_device(lcd->spi);
    }
    if (lcd->owns_bus) {
        spi_bus_free(lcd->spi_host);
    }
    if (lcd->dma_buf != NULL) {
        heap_caps_free(lcd->dma_buf);
    }
    if (lcd->lock != NULL) {
        vSemaphoreDelete(lcd->lock);
    }
    free(lcd);
    return ESP_OK;
}

esp_err_t gc9a01_reset(gc9a01_t *lcd)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (lcd->rst_pin >= 0) {
        gpio_set_level(lcd->rst_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(lcd->rst_pin, 1);
        vTaskDelay(pdMS_TO_TICKS(120));
        return ESP_OK;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = write_cmd(lcd, CMD_SWRESET);
    xSemaphoreGive(lcd->lock);
    vTaskDelay(pdMS_TO_TICKS(120));
    return err;
}

esp_err_t gc9a01_set_rotation(gc9a01_t *lcd, gc9a01_rotation_t rotation)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t madctl = MADCTL_BGR;
    switch (rotation) {
    case GC9A01_ROT_0:   madctl = MADCTL_MX | MADCTL_BGR; break;
    case GC9A01_ROT_90:  madctl = MADCTL_MV | MADCTL_BGR; break;
    case GC9A01_ROT_180: madctl = MADCTL_MY | MADCTL_BGR; break;
    case GC9A01_ROT_270: madctl = MADCTL_MX | MADCTL_MY | MADCTL_MV | MADCTL_BGR; break;
    default: return ESP_ERR_INVALID_ARG;
    }
    lcd->rotation = rotation;
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = write_cmd_u8(lcd, CMD_MADCTL, madctl);
    xSemaphoreGive(lcd->lock);
    return err;
}

esp_err_t gc9a01_invert_display(gc9a01_t *lcd, bool invert)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = write_cmd(lcd, invert ? CMD_INVON : CMD_INVOFF);
    xSemaphoreGive(lcd->lock);
    return err;
}

esp_err_t gc9a01_display_on(gc9a01_t *lcd, bool on)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = write_cmd(lcd, on ? CMD_DISPON : CMD_DISPOFF);
    xSemaphoreGive(lcd->lock);
    return err;
}

esp_err_t gc9a01_sleep(gc9a01_t *lcd, bool sleep)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = write_cmd(lcd, sleep ? CMD_SLPIN : CMD_SLPOUT);
    xSemaphoreGive(lcd->lock);
    vTaskDelay(pdMS_TO_TICKS(120));
    return err;
}

esp_err_t gc9a01_set_backlight(gc9a01_t *lcd, uint8_t percent)
{
    if (lcd == NULL || lcd->bl_pin < 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (percent > 100) {
        percent = 100;
    }
    uint32_t duty = (uint32_t)((percent * 255U) / 100U);
    ESP_RETURN_ON_ERROR(ledc_set_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL, duty), TAG, "set duty");
    return ledc_update_duty(BL_LEDC_MODE, BL_LEDC_CHANNEL);
}

/* ------------------------------------------------------------------------ */
/*  Piksel & Transfer Bitmap                                                */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_fill_screen(gc9a01_t *lcd, uint16_t color)
{
    return gc9a01_fill_rect(lcd, 0, 0, GC9A01_WIDTH, GC9A01_HEIGHT, color);
}

esp_err_t gc9a01_draw_pixel(gc9a01_t *lcd, int16_t x, int16_t y, uint16_t color)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = draw_pixel_unlocked(lcd, x, y, color);
    xSemaphoreGive(lcd->lock);
    return err;
}

static esp_err_t draw_bitmap_internal(gc9a01_t *lcd, int16_t x, int16_t y,
                                      int16_t w, int16_t h,
                                      const uint16_t *data, bool swap_bytes)
{
    if (lcd == NULL || data == NULL || w <= 0 || h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x < 0 || y < 0 || x + w > GC9A01_WIDTH || y + h > GC9A01_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = set_window(lcd, (uint16_t)x, (uint16_t)y,
                               (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    size_t total = (size_t)w * (size_t)h;
    size_t offset = 0;

    while (err == ESP_OK && total > 0) {
        size_t chunk = (total < DMA_BUF_PIXELS) ? total : DMA_BUF_PIXELS;
        if (swap_bytes) {
            for (size_t i = 0; i < chunk; i++) {
                lcd->dma_buf[i] = swap16(data[offset + i]);
            }
        } else {
            memcpy(lcd->dma_buf, data + offset, chunk * sizeof(uint16_t));
        }
        err = write_data(lcd, lcd->dma_buf, chunk * sizeof(uint16_t));
        offset += chunk;
        total -= chunk;
    }

    xSemaphoreGive(lcd->lock);
    return err;
}

esp_err_t gc9a01_draw_bitmap(gc9a01_t *lcd, int16_t x, int16_t y,
                             int16_t w, int16_t h, const uint16_t *rgb565)
{
    return draw_bitmap_internal(lcd, x, y, w, h, rgb565, true);
}

esp_err_t gc9a01_draw_bitmap_be(gc9a01_t *lcd, int16_t x, int16_t y,
                                int16_t w, int16_t h, const uint16_t *rgb565_be)
{
    return draw_bitmap_internal(lcd, x, y, w, h, rgb565_be, false);
}

/* ------------------------------------------------------------------------ */
/*  Primitif Grafis 2D                                                      */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_draw_hline(gc9a01_t *lcd, int16_t x, int16_t y, int16_t w, uint16_t color)
{
    return gc9a01_fill_rect(lcd, x, y, w, 1, color);
}

esp_err_t gc9a01_draw_vline(gc9a01_t *lcd, int16_t x, int16_t y, int16_t h, uint16_t color)
{
    return gc9a01_fill_rect(lcd, x, y, 1, h, color);
}

esp_err_t gc9a01_draw_line(gc9a01_t *lcd, int16_t x0, int16_t y0,
                           int16_t x1, int16_t y1, uint16_t color)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x0 == x1) {
        int16_t y = (y0 < y1) ? y0 : y1;
        return gc9a01_draw_vline(lcd, x0, y, (int16_t)(abs(y1 - y0) + 1), color);
    }
    if (y0 == y1) {
        int16_t x = (x0 < x1) ? x0 : x1;
        return gc9a01_draw_hline(lcd, x, y0, (int16_t)(abs(x1 - x0) + 1), color);
    }

    int16_t dx = (int16_t)abs(x1 - x0);
    int16_t dy = (int16_t)-abs(y1 - y0);
    int16_t sx = (x0 < x1) ? 1 : -1;
    int16_t sy = (y0 < y1) ? 1 : -1;
    int16_t err_val = dx + dy;

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    while (1) {
        draw_pixel_unlocked(lcd, x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int16_t e2 = (int16_t)(2 * err_val);
        if (e2 >= dy) { err_val += dy; x0 += sx; }
        if (e2 <= dx) { err_val += dx; y0 += sy; }
    }
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_draw_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                           int16_t w, int16_t h, uint16_t color)
{
    if (w <= 0 || h <= 0) {
        return ESP_OK;
    }
    gc9a01_draw_hline(lcd, x, y, w, color);
    gc9a01_draw_hline(lcd, x, (int16_t)(y + h - 1), w, color);
    gc9a01_draw_vline(lcd, x, y, h, color);
    return gc9a01_draw_vline(lcd, (int16_t)(x + w - 1), y, h, color);
}

esp_err_t gc9a01_fill_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                           int16_t w, int16_t h, uint16_t color)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = fill_rect_unlocked(lcd, x, y, w, h, color);
    xSemaphoreGive(lcd->lock);
    return err;
}

static void draw_circle_helper(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t r, uint8_t cornername, uint16_t color)
{
    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t x = 0;
    int16_t y = r;

    while (x < y) {
        if (f >= 0) { y--; ddF_y += 2; f += ddF_y; }
        x++; ddF_x += 2; f += ddF_x;
        if (cornername & 0x4) {
            draw_pixel_unlocked(lcd, x0 + x, y0 + y, color);
            draw_pixel_unlocked(lcd, x0 + y, y0 + x, color);
        }
        if (cornername & 0x2) {
            draw_pixel_unlocked(lcd, x0 + x, y0 - y, color);
            draw_pixel_unlocked(lcd, x0 + y, y0 - x, color);
        }
        if (cornername & 0x8) {
            draw_pixel_unlocked(lcd, x0 - y, y0 + x, color);
            draw_pixel_unlocked(lcd, x0 - x, y0 + y, color);
        }
        if (cornername & 0x1) {
            draw_pixel_unlocked(lcd, x0 - y, y0 - x, color);
            draw_pixel_unlocked(lcd, x0 - x, y0 - y, color);
        }
    }
}

static void fill_circle_helper(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t r, uint8_t corners, int16_t delta, uint16_t color)
{
    int16_t f = (int16_t)(1 - r);
    int16_t ddF_x = 1;
    int16_t ddF_y = (int16_t)(-2 * r);
    int16_t x = 0;
    int16_t y = r;
    int16_t px = x;
    int16_t py = y;

    delta++;
    while (x < y) {
        if (f >= 0) { y--; ddF_y += 2; f += ddF_y; }
        x++; ddF_x += 2; f += ddF_x;
        if (x < (y + 1)) {
            if (corners & 1) fill_rect_unlocked(lcd, x0 + x, y0 - y, 1, 2 * y + delta, color);
            if (corners & 2) fill_rect_unlocked(lcd, x0 - x, y0 - y, 1, 2 * y + delta, color);
        }
        if (y != py) {
            if (corners & 1) fill_rect_unlocked(lcd, x0 + py, y0 - px, 1, 2 * px + delta, color);
            if (corners & 2) fill_rect_unlocked(lcd, x0 - py, y0 - px, 1, 2 * px + delta, color);
            py = y;
        }
        px = x;
    }
}

esp_err_t gc9a01_draw_round_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                                 int16_t w, int16_t h, int16_t r, uint16_t color)
{
    if (lcd == NULL) return ESP_ERR_INVALID_ARG;
    int16_t max_r = ((w < h) ? w : h) / 2;
    if (r > max_r) r = max_r;

    gc9a01_draw_hline(lcd, x + r, y, w - 2 * r, color);
    gc9a01_draw_hline(lcd, x + r, y + h - 1, w - 2 * r, color);
    gc9a01_draw_vline(lcd, x, y + r, h - 2 * r, color);
    gc9a01_draw_vline(lcd, x + w - 1, y + r, h - 2 * r, color);

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    draw_circle_helper(lcd, x + r, y + r, r, 1, color);
    draw_circle_helper(lcd, x + w - r - 1, y + r, r, 2, color);
    draw_circle_helper(lcd, x + w - r - 1, y + h - r - 1, r, 4, color);
    draw_circle_helper(lcd, x + r, y + h - r - 1, r, 8, color);
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_fill_round_rect(gc9a01_t *lcd, int16_t x, int16_t y,
                                 int16_t w, int16_t h, int16_t r, uint16_t color)
{
    if (lcd == NULL) return ESP_ERR_INVALID_ARG;
    int16_t max_r = ((w < h) ? w : h) / 2;
    if (r > max_r) r = max_r;

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    fill_rect_unlocked(lcd, x + r, y, w - 2 * r, h, color);
    fill_circle_helper(lcd, x + w - r - 1, y + r, r, 1, h - 2 * r - 1, color);
    fill_circle_helper(lcd, x + r, y + r, r, 2, h - 2 * r - 1, color);
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_draw_circle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r, uint16_t color)
{
    if (lcd == NULL || r < 0) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    draw_pixel_unlocked(lcd, cx, cy + r, color);
    draw_pixel_unlocked(lcd, cx, cy - r, color);
    draw_pixel_unlocked(lcd, cx + r, cy, color);
    draw_pixel_unlocked(lcd, cx - r, cy, color);
    draw_circle_helper(lcd, cx, cy, r, 0x0F, color);
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_fill_circle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r, uint16_t color)
{
    if (lcd == NULL || r < 0) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    fill_rect_unlocked(lcd, cx, cy - r, 1, 2 * r + 1, color);
    fill_circle_helper(lcd, cx, cy, r, 3, 0, color);
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_draw_triangle(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t x1, int16_t y1,
                               int16_t x2, int16_t y2, uint16_t color)
{
    gc9a01_draw_line(lcd, x0, y0, x1, y1, color);
    gc9a01_draw_line(lcd, x1, y1, x2, y2, color);
    return gc9a01_draw_line(lcd, x2, y2, x0, y0, color);
}

static inline void swap_i16(int16_t *a, int16_t *b)
{
    int16_t t = *a; *a = *b; *b = t;
}

esp_err_t gc9a01_fill_triangle(gc9a01_t *lcd, int16_t x0, int16_t y0,
                               int16_t x1, int16_t y1,
                               int16_t x2, int16_t y2, uint16_t color)
{
    if (lcd == NULL) return ESP_ERR_INVALID_ARG;
    if (y0 > y1) { swap_i16(&y0, &y1); swap_i16(&x0, &x1); }
    if (y1 > y2) { swap_i16(&y2, &y1); swap_i16(&x2, &x1); }
    if (y0 > y1) { swap_i16(&y0, &y1); swap_i16(&x0, &x1); }

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    if (y0 == y2) {
        int16_t a = x0, b = x0;
        if (x1 < a) a = x1; else if (x1 > b) b = x1;
        if (x2 < a) a = x2; else if (x2 > b) b = x2;
        fill_rect_unlocked(lcd, a, y0, b - a + 1, 1, color);
        xSemaphoreGive(lcd->lock);
        return ESP_OK;
    }

    int16_t dx01 = x1 - x0, dy01 = y1 - y0;
    int16_t dx02 = x2 - x0, dy02 = y2 - y0;
    int16_t dx12 = x2 - x1, dy12 = y2 - y1;
    int32_t sa = 0, sb = 0;
    int16_t last = (y1 == y2) ? y1 : (y1 - 1);

    int16_t y;
    for (y = y0; y <= last; y++) {
        int16_t a = (int16_t)(x0 + sa / dy01);
        int16_t b = (int16_t)(x0 + sb / dy02);
        sa += dx01;
        sb += dx02;
        if (a > b) swap_i16(&a, &b);
        fill_rect_unlocked(lcd, a, y, b - a + 1, 1, color);
    }

    sa = (int32_t)dx12 * (y - y1);
    sb = (int32_t)dx02 * (y - y0);
    for (; y <= y2; y++) {
        int16_t a = (int16_t)(x1 + sa / dy12);
        int16_t b = (int16_t)(x0 + sb / dy02);
        sa += dx12;
        sb += dx02;
        if (a > b) swap_i16(&a, &b);
        fill_rect_unlocked(lcd, a, y, b - a + 1, 1, color);
    }

    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

/* ------------------------------------------------------------------------ */
/*  Fungsi Khusus Layar Bulat                                               */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_draw_arc(gc9a01_t *lcd, int16_t cx, int16_t cy,
                          int16_t r, int16_t thickness,
                          int16_t start_deg, int16_t end_deg, uint16_t color)
{
    if (lcd == NULL || r <= 0 || thickness <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (end_deg < start_deg) {
        return ESP_OK;
    }

    int16_t r_in = r - thickness + 1;
    if (r_in < 0) r_in = 0;

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    for (int16_t deg = start_deg; deg <= end_deg; deg++) {
        double rad = ((double)deg - 90.0) * (M_PI / 180.0);
        double cs = cos(rad);
        double sn = sin(rad);
        for (int16_t rr = r_in; rr <= r; rr++) {
            int16_t px = (int16_t)lround((double)cx + (double)rr * cs);
            int16_t py = (int16_t)lround((double)cy + (double)rr * sn);
            draw_pixel_unlocked(lcd, px, py, color);
        }
    }
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_draw_needle(gc9a01_t *lcd, int16_t cx, int16_t cy,
                             int16_t r_inner, int16_t r_outer,
                             float angle_deg, uint16_t color)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    double rad = ((double)angle_deg - 90.0) * (M_PI / 180.0);
    double cs = cos(rad);
    double sn = sin(rad);
    int16_t x0 = (int16_t)lround((double)cx + (double)r_inner * cs);
    int16_t y0 = (int16_t)lround((double)cy + (double)r_inner * sn);
    int16_t x1 = (int16_t)lround((double)cx + (double)r_outer * cs);
    int16_t y1 = (int16_t)lround((double)cy + (double)r_outer * sn);
    return gc9a01_draw_line(lcd, x0, y0, x1, y1, color);
}

/* ------------------------------------------------------------------------ */
/*  Teks & Font                                                             */
/* ------------------------------------------------------------------------ */

void gc9a01_set_cursor(gc9a01_t *lcd, int16_t x, int16_t y)
{
    if (lcd != NULL) {
        lcd->cursor_x = x;
        lcd->cursor_y = y;
    }
}

void gc9a01_set_text_color(gc9a01_t *lcd, uint16_t fg, uint16_t bg, bool transparent_bg)
{
    if (lcd != NULL) {
        lcd->text_fg = fg;
        lcd->text_bg = bg;
        lcd->text_transparent = transparent_bg;
    }
}

void gc9a01_set_text_size(gc9a01_t *lcd, uint8_t size)
{
    if (lcd != NULL) {
        lcd->text_size = (size == 0) ? 1 : size;
    }
}

esp_err_t gc9a01_draw_char(gc9a01_t *lcd, int16_t x, int16_t y, char c,
                           uint16_t fg, uint16_t bg, bool transparent_bg, uint8_t size)
{
    if (lcd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (size == 0) size = 1;
    uint8_t idx = (c >= 0x20 && c <= 0x7E) ? (uint8_t)(c - 0x20) : 0;

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    for (int8_t col = 0; col < 5; col++) {
        uint8_t line = s_font5x7[idx][col];
        for (int8_t row = 0; row < 7; row++) {
            bool on = (line & (1U << row)) != 0;
            if (on) {
                fill_rect_unlocked(lcd, x + col * size, y + row * size, size, size, fg);
            } else if (!transparent_bg) {
                fill_rect_unlocked(lcd, x + col * size, y + row * size, size, size, bg);
            }
        }
    }
    if (!transparent_bg) {
        fill_rect_unlocked(lcd, x + 5 * size, y, size, 7 * size, bg);
    }
    xSemaphoreGive(lcd->lock);
    return ESP_OK;
}

esp_err_t gc9a01_print(gc9a01_t *lcd, const char *str)
{
    if (lcd == NULL || str == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t sz = lcd->text_size;
    while (*str) {
        char c = *str++;
        if (c == '\n') {
            lcd->cursor_x = 0;
            lcd->cursor_y += (int16_t)(8 * sz);
            continue;
        }
        if (c == '\r') {
            continue;
        }
        gc9a01_draw_char(lcd, lcd->cursor_x, lcd->cursor_y, c,
                         lcd->text_fg, lcd->text_bg, lcd->text_transparent, sz);
        lcd->cursor_x += (int16_t)(6 * sz);
    }
    return ESP_OK;
}

esp_err_t gc9a01_printf(gc9a01_t *lcd, const char *fmt, ...)
{
    if (lcd == NULL || fmt == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return gc9a01_print(lcd, buf);
}

void gc9a01_get_text_size(gc9a01_t *lcd, const char *str, int16_t *out_w, int16_t *out_h)
{
    uint8_t sz = (lcd != NULL) ? lcd->text_size : 1;
    size_t len = (str != NULL) ? strlen(str) : 0;
    if (out_w) *out_w = (int16_t)(len * 6 * sz);
    if (out_h) *out_h = (int16_t)(7 * sz);
}

/* ------------------------------------------------------------------------ */
/*  Foto & Animasi dari LittleFS / VFS                                      */
/* ------------------------------------------------------------------------ */

esp_err_t gc9a01_draw_raw_file(gc9a01_t *lcd, int16_t x, int16_t y,
                               int16_t w, int16_t h, const char *path)
{
    if (lcd == NULL || path == NULL || w <= 0 || h <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (x < 0 || y < 0 || x + w > GC9A01_WIDTH || y + h > GC9A01_HEIGHT) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "Gagal buka file: %s", path);
        return ESP_ERR_NOT_FOUND;
    }

    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    esp_err_t err = set_window(lcd, (uint16_t)x, (uint16_t)y,
                               (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    size_t total = (size_t)w * (size_t)h;
    while (err == ESP_OK && total > 0) {
        size_t chunk = (total < DMA_BUF_PIXELS) ? total : DMA_BUF_PIXELS;
        size_t nread = fread(lcd->dma_buf, sizeof(uint16_t), chunk, f);
        if (nread == 0) {
            err = ESP_ERR_INVALID_SIZE;
            break;
        }
        err = write_data(lcd, lcd->dma_buf, nread * sizeof(uint16_t));
        total -= nread;
    }
    xSemaphoreGive(lcd->lock);
    fclose(f);
    return err;
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)(p[0] | ((uint32_t)p[1] << 8) |
                      ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

esp_err_t gc9a01_draw_bmp_file(gc9a01_t *lcd, int16_t x, int16_t y, const char *path)
{
    if (lcd == NULL || path == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "Gagal buka BMP: %s", path);
        return ESP_ERR_NOT_FOUND;
    }

    uint8_t hdr[54];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) || hdr[0] != 'B' || hdr[1] != 'M') {
        fclose(f);
        return ESP_ERR_INVALID_ARG;
    }

    uint32_t data_offset = read_le32(&hdr[10]);
    int32_t bmp_w = (int32_t)read_le32(&hdr[18]);
    int32_t bmp_h_raw = (int32_t)read_le32(&hdr[22]);
    uint16_t bpp = read_le16(&hdr[28]);
    uint32_t compression = read_le32(&hdr[30]);

    bool top_down = (bmp_h_raw < 0);
    int32_t bmp_h = top_down ? -bmp_h_raw : bmp_h_raw;

    if (bpp != 24 || compression != 0 || bmp_w <= 0 || bmp_h <= 0 ||
        x < 0 || y < 0 || x + bmp_w > GC9A01_WIDTH || y + bmp_h > GC9A01_HEIGHT) {
        ESP_LOGE(TAG, "BMP harus 24-bit tanpa kompresi dan muat di layar");
        fclose(f);
        return ESP_ERR_NOT_SUPPORTED;
    }

    size_t row_padded = ((size_t)bmp_w * 3U + 3U) & ~3U;
    uint8_t *row_buf = malloc(row_padded);
    if (row_buf == NULL) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_OK;
    xSemaphoreTake(lcd->lock, portMAX_DELAY);
    for (int32_t r = 0; r < bmp_h && err == ESP_OK; r++) {
        int32_t src_row = top_down ? r : (bmp_h - 1 - r);
        long pos = (long)data_offset + (long)src_row * (long)row_padded;
        if (fseek(f, pos, SEEK_SET) != 0 || fread(row_buf, 1, row_padded, f) != row_padded) {
            err = ESP_FAIL;
            break;
        }
        for (int32_t c = 0; c < bmp_w; c++) {
            uint8_t b = row_buf[c * 3 + 0];
            uint8_t g = row_buf[c * 3 + 1];
            uint8_t rv = row_buf[c * 3 + 2];
            lcd->dma_buf[c] = swap16(gc9a01_color565(rv, g, b));
        }
        err = set_window(lcd, (uint16_t)x, (uint16_t)(y + r),
                         (uint16_t)(x + bmp_w - 1), (uint16_t)(y + r));
        if (err == ESP_OK) {
            err = write_data(lcd, lcd->dma_buf, (size_t)bmp_w * sizeof(uint16_t));
        }
    }
    xSemaphoreGive(lcd->lock);

    free(row_buf);
    fclose(f);
    return err;
}

esp_err_t gc9a01_play_anim_file(gc9a01_t *lcd, int16_t x, int16_t y,
                                const char *path, uint32_t loops,
                                volatile bool *stop_flag)
{
    if (lcd == NULL || path == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "Gagal buka animasi: %s", path);
        return ESP_ERR_NOT_FOUND;
    }

    gc9a01_anim_header_t hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        memcmp(hdr.magic, "GC9A", 4) != 0 ||
        hdr.width == 0 || hdr.height == 0 || hdr.frame_count == 0) {
        fclose(f);
        return ESP_ERR_INVALID_ARG;
    }

    if (x < 0 || y < 0 || x + hdr.width > GC9A01_WIDTH || y + hdr.height > GC9A01_HEIGHT) {
        fclose(f);
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = ESP_OK;
    uint32_t done_loops = 0;

    while ((loops == 0 || done_loops < loops) && (stop_flag == NULL || !(*stop_flag))) {
        fseek(f, sizeof(hdr), SEEK_SET);
        for (uint16_t frame = 0; frame < hdr.frame_count; frame++) {
            if (stop_flag != NULL && *stop_flag) {
                break;
            }
            xSemaphoreTake(lcd->lock, portMAX_DELAY);
            err = set_window(lcd, (uint16_t)x, (uint16_t)y,
                             (uint16_t)(x + hdr.width - 1), (uint16_t)(y + hdr.height - 1));
            size_t total = (size_t)hdr.width * (size_t)hdr.height;
            while (err == ESP_OK && total > 0) {
                size_t chunk = (total < DMA_BUF_PIXELS) ? total : DMA_BUF_PIXELS;
                size_t nread = fread(lcd->dma_buf, sizeof(uint16_t), chunk, f);
                if (nread != chunk) {
                    err = ESP_ERR_INVALID_SIZE;
                    break;
                }
                err = write_data(lcd, lcd->dma_buf, nread * sizeof(uint16_t));
                total -= nread;
            }
            xSemaphoreGive(lcd->lock);

            if (err != ESP_OK) {
                break;
            }
            if (hdr.frame_delay_ms > 0) {
                vTaskDelay(pdMS_TO_TICKS(hdr.frame_delay_ms));
            }
        }
        if (err != ESP_OK) {
            break;
        }
        done_loops++;
    }

    fclose(f);
    return err;
}
