# LoRa Library (SX1276/77/78/79) untuk ESP32

Library LoRa sederhana untuk chip SX1276/77/78/79 (termasuk modul Ra-02) berbasis SPI yang kompatibel dengan ESP-IDF 5.x dan 6.x.

Fitur utama:

- inisialisasi SPI, reset chip, dan cek versi otomatis
- kirim data mentah, string, atau teks berformat (`lora_printf()`)
- terima blocking, RX single, atau terus-menerus di background dengan callback
- RSSI, SNR, dan frequency error tiap paket
- Channel Activity Detection (CAD) dan pemindaian kebisingan kanal
- semua parameter radio bisa diubah saat runtime lewat setter
- hitung airtime, bitrate, dan durasi simbol
- mode interrupt (DIO0) atau polling jika DIO0 tidak disambung

---

## Struktur komponen

```text
components/
└── lora/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── lora.h
    └── src/
        └── lora.c
```

Catatan: nama file source yang dipakai adalah `lora.c`, sedangkan header utamanya adalah `lora.h`.

---

## Instalasi

Letakkan folder `lora` di dalam folder `components/` project ESP-IDF Anda.

Contoh struktur project:

```text
my_project/
├── CMakeLists.txt
├── main/
│   └── main.c
└── components/
    └── lora/
        ├── CMakeLists.txt
        ├── include/
        │   └── lora.h
        └── src/
            └── lora.c
```

Pastikan komponen terdaftar oleh `idf_component_register()` dalam `components/lora/CMakeLists.txt`, dan dependensi driver SPI serta GPIO tercantum di `REQUIRES`.

---

## Wiring SPI

Library ini tidak punya pin default. Semua pin ditentukan lewat macro `LORA_CONFIG_DEFAULT(mosi, miso, sck, nss, rst, dio0)`.

Pengaturan default lainnya:

- SPI host = `SPI2_HOST`
- clock SPI = 4 MHz (maksimum 10 MHz)
- chip harus membalas versi `0x12` pada register versi

Contoh koneksi (nomor GPIO hanya contoh, sesuaikan dengan board Anda):

```text
ESP32          Ra-02 (SX127x)
--------------------------
GPIO23  <-> MOSI
GPIO19  <-> MISO
GPIO18  <-> SCK
GPIO5   <-> NSS
GPIO14  <-> RST
GPIO26  <-> DIO0
GND     <-> GND
3.3V    <-> VCC
```

> Gunakan power 3.3V (bukan 5V) dan pastikan ground terhubung dengan benar. Gunakan `LORA_PIN_UNUSED` untuk `rst` atau `dio0` jika tidak disambung. Tanpa DIO0 library bekerja dengan polling.

---

## API

Header utama:

```c
#include "lora.h"
```

### Fungsi yang tersedia

```c
/* Mulai / selesai */
esp_err_t lora_begin(const lora_config_t *cfg, lora_t **out_radio);
esp_err_t lora_end(lora_t *radio);

/* Kirim */
esp_err_t lora_send(lora_t *radio, const void *data, size_t len, uint32_t timeout_ms);
esp_err_t lora_send_string(lora_t *radio, const char *str);
esp_err_t lora_printf(lora_t *radio, const char *fmt, ...);

/* Terima */
esp_err_t lora_receive(lora_t *radio, lora_packet_t *pkt, uint32_t timeout_ms);
esp_err_t lora_receive_single(lora_t *radio, lora_packet_t *pkt);
esp_err_t lora_start_receive(lora_t *radio, lora_rx_cb_t cb, void *user_ctx);
esp_err_t lora_stop_receive(lora_t *radio);

/* Deteksi kanal, daya, dan status */
esp_err_t lora_channel_busy(lora_t *radio, bool *detected);
esp_err_t lora_get_channel_rssi(lora_t *radio, int *rssi_dbm);
esp_err_t lora_scan(lora_t *radio, uint32_t start_hz, uint32_t stop_hz, uint32_t step_hz,
                    int samples, lora_scan_result_t *results, size_t max_results,
                    size_t *out_count);
esp_err_t lora_scan_print(lora_t *radio, uint32_t start_hz, uint32_t stop_hz,
                          uint32_t step_hz, uint32_t *best_hz);
esp_err_t lora_sleep(lora_t *radio);
esp_err_t lora_standby(lora_t *radio);

/* Setter */
esp_err_t lora_set_frequency(lora_t *radio, uint32_t hz);
esp_err_t lora_set_sf(lora_t *radio, lora_sf_t sf);
esp_err_t lora_set_bw(lora_t *radio, lora_bw_t bw);
esp_err_t lora_set_cr(lora_t *radio, lora_cr_t cr);
esp_err_t lora_set_preamble_len(lora_t *radio, uint16_t symbols);
esp_err_t lora_set_sync_word(lora_t *radio, uint8_t sync_word);
esp_err_t lora_set_crc(lora_t *radio, bool enable);
esp_err_t lora_set_header_mode(lora_t *radio, lora_header_t mode, uint8_t implicit_payload_len);
esp_err_t lora_set_invert_iq(lora_t *radio, bool invert);
esp_err_t lora_set_tx_power(lora_t *radio, int8_t dbm);
esp_err_t lora_set_tx_power_mw(lora_t *radio, float mw);
esp_err_t lora_set_pa_pin(lora_t *radio, lora_pa_pin_t pin);
esp_err_t lora_set_pa_ramp(lora_t *radio, lora_pa_ramp_t ramp);
esp_err_t lora_set_ocp(lora_t *radio, uint16_t ma);
esp_err_t lora_set_lna_gain(lora_t *radio, lora_lna_gain_t gain);
esp_err_t lora_set_lna_boost_hf(lora_t *radio, bool enable);
esp_err_t lora_set_ldro(lora_t *radio, lora_ldro_t mode);
esp_err_t lora_set_rx_timeout_symbols(lora_t *radio, uint16_t symbols);
esp_err_t lora_apply_config(lora_t *radio, const lora_config_t *cfg);

/* Informasi */
esp_err_t lora_get_config(lora_t *radio, lora_config_t *out_cfg);
uint32_t  lora_get_airtime_ms(lora_t *radio, size_t payload_len);
float     lora_get_bitrate_bps(lora_t *radio);
float     lora_get_symbol_time_us(lora_t *radio);
void      lora_print_config(lora_t *radio);
int8_t    lora_mw_to_dbm(float mw);
float     lora_dbm_to_mw(float dbm);

/* Akses register mentah */
uint8_t   lora_read_reg(lora_t *radio, uint8_t reg);
void      lora_write_reg(lora_t *radio, uint8_t reg, uint8_t value);
```

### Tipe callback dan paket

```c
typedef void (*lora_rx_cb_t)(lora_t *radio, const lora_packet_t *pkt, void *user_ctx);

typedef struct {
    uint8_t  data[LORA_MAX_PAYLOAD + 1];   /* selalu diakhiri '\0' */
    uint8_t  len;
    int16_t  rssi;                         /* dBm */
    float    snr;                          /* dB */
    int32_t  freq_error_hz;
    bool     crc_ok;
    int64_t  timestamp_us;
} lora_packet_t;
```

### Penjelasan

#### `lora_begin(cfg, out_radio)`
Menginisialisasi bus SPI, mereset chip, memeriksa versi chip, mengaktifkan interrupt DIO0 (jika dipakai), lalu menerapkan seluruh konfigurasi. Mengembalikan `ESP_ERR_NOT_FOUND` jika chip tidak terdeteksi.

#### `lora_end(radio)`
Menghentikan penerimaan, menidurkan radio, dan membebaskan semua resource.

#### `lora_send(radio, data, len, timeout_ms)`
Mengirim data (1..255 byte). `timeout_ms = 0` berarti otomatis (airtime + 1,5 detik). Pada mode header implicit, `len` harus sama dengan `implicit_payload_len`.

#### `lora_send_string(radio, str)` dan `lora_printf(radio, fmt, ...)`
`lora_send_string()` mengirim string C tanpa `'\0'` di ujung. `lora_printf()` mengirim teks berformat seperti `printf`, maksimum 255 karakter.

#### `lora_receive(radio, pkt, timeout_ms)`
Menerima satu paket secara blocking. `timeout_ms` boleh `LORA_WAIT_FOREVER`.

- `ESP_ERR_TIMEOUT` : tidak ada paket dalam batas waktu
- `ESP_ERR_INVALID_CRC` : CRC salah (kecuali `keep_crc_error_packets = true`)
- `ESP_ERR_INVALID_STATE` : `lora_start_receive()` sedang aktif

#### `lora_receive_single(radio, pkt)`
Menerima satu paket dengan mode RX single. Batas waktu ditentukan oleh `rx_timeout_symbols`.

#### `lora_start_receive(radio, cb, user_ctx)` dan `lora_stop_receive(radio)`
Menerima terus-menerus di task background dan memanggil `cb` untuk setiap paket masuk. Callback boleh memanggil `lora_send()`. `lora_stop_receive()` juga boleh dipanggil dari dalam callback.

#### `lora_channel_busy(radio, detected)`
Channel Activity Detection (CAD). `*detected = true` jika ada preamble LoRa di kanal.

#### `lora_get_channel_rssi(radio, rssi_dbm)`
Membaca RSSI kanal saat ini (dBm), cocok untuk memeriksa kebisingan.

#### `lora_scan(...)` dan `lora_scan_print(...)`
Memindai banyak kanal dan mengukur kebisingan tiap kanal untuk memilih frekuensi yang sepi. Setelah selesai, frekuensi dan mode radio dikembalikan seperti semula.

- `samples` : jumlah pembacaan per kanal (1..200), disarankan 20
- `results` : array milik Anda, ukurannya minimal jumlah kanal yang dipindai
- `lora_scan_print()` mencetak tabel hasil ke log, dan `best_hz` (boleh `NULL`) diisi kanal paling sepi

#### `lora_sleep(radio)` dan `lora_standby(radio)`
Mengubah mode radio. Keduanya mengembalikan `ESP_ERR_INVALID_STATE` jika penerimaan background sedang aktif.

#### Setter `lora_set_*()` dan `lora_apply_config()`
Mengubah parameter radio kapan saja setelah `lora_begin()`. Jika penerimaan background sedang aktif, RX dihentikan sementara lalu dilanjutkan otomatis. `lora_apply_config()` menerapkan seluruh struct konfigurasi sekaligus, sedangkan pin hardware diabaikan.

#### `lora_get_airtime_ms()`, `lora_get_bitrate_bps()`, `lora_get_symbol_time_us()`
Menghitung waktu di udara untuk panjang payload tertentu, bitrate efektif, dan durasi satu simbol berdasarkan konfigurasi saat ini.

#### `lora_print_config(radio)`
Mencetak seluruh konfigurasi aktif ke log.

#### `lora_read_reg()` dan `lora_write_reg()`
Akses register SX127x mentah untuk pengguna mahir.

---

## Contoh penggunaan

```c
#include <stdio.h>
#include "lora.h"

#define PIN_MOSI 23
#define PIN_MISO 19
#define PIN_SCK  18
#define PIN_NSS  5
#define PIN_RST  14
#define PIN_DIO0 26

void app_main(void)
{
    lora_config_t cfg = LORA_CONFIG_DEFAULT(PIN_MOSI, PIN_MISO, PIN_SCK,
                                            PIN_NSS, PIN_RST, PIN_DIO0);
    lora_t *radio;
    ESP_ERROR_CHECK(lora_begin(&cfg, &radio));

    lora_send_string(radio, "halo");
    lora_printf(radio, "Temp: %.1f C", 32.5f);
}
```

Contoh lain, terima blocking dengan timeout 5 detik:

```c
#include <stdio.h>
#include "lora.h"

void app_main(void)
{
    lora_config_t cfg = LORA_CONFIG_DEFAULT(23, 19, 18, 5, 14, 26);
    lora_t *radio;
    ESP_ERROR_CHECK(lora_begin(&cfg, &radio));

    lora_packet_t pkt;
    esp_err_t err = lora_receive(radio, &pkt, 5000);
    if (err == ESP_OK) {
        printf("%s (RSSI %d, SNR %.1f)\n", (char *)pkt.data, pkt.rssi, pkt.snr);
    } else if (err == ESP_ERR_TIMEOUT) {
        printf("Tidak ada paket\n");
    }
}
```

Contoh lain, terima terus-menerus dengan callback:

```c
#include <stdio.h>
#include "lora.h"

static void on_rx(lora_t *radio, const lora_packet_t *pkt, void *user_ctx)
{
    printf("RX %d byte: %s (RSSI %d dBm)\n", pkt->len, (char *)pkt->data, pkt->rssi);
    lora_send_string(radio, "ack");
}

void app_main(void)
{
    lora_config_t cfg = LORA_CONFIG_DEFAULT(23, 19, 18, 5, 14, 26);
    lora_t *radio;
    ESP_ERROR_CHECK(lora_begin(&cfg, &radio));

    ESP_ERROR_CHECK(lora_start_receive(radio, on_rx, NULL));
}
```

Contoh lain, cari kanal paling sepi:

```c
uint32_t best_hz = 0;
lora_scan_print(radio, 433000000, 434000000, 200000, &best_hz);
lora_set_frequency(radio, best_hz);
```

---

## Catatan implementasi

Library ini memakai satu mutex untuk semua operasi radio, sehingga fungsi-fungsinya aman dipanggil dari beberapa task.

Beberapa aspek penting:

- penerimaan background memakai satu task internal bernama `lora_rx` (stack 4096, prioritas 5)
- DIO0 dipakai sebagai interrupt (rising edge) untuk membangunkan task; jika `pin_dio0 = LORA_PIN_UNUSED`, library beralih ke polling
- buffer SPI dialokasikan di memori yang kompatibel dengan DMA
- SF6 mewajibkan header implicit, sehingga library mengubahnya otomatis dan mencetak warning
- LDRO (Low Data Rate Optimize) mode `AUTO` aktif otomatis bila durasi simbol lebih dari 16 ms
- errata sensitivitas untuk BW 500 kHz diterapkan otomatis
- daya TX dibatasi sesuai pin PA: 2..20 dBm untuk `PA_BOOST` (di atas 17 dBm memakai PA DAC dan batas OCP dinaikkan minimal 140 mA), 0..14 dBm untuk `RFO`
- daya TX bisa diberikan dalam dBm (`tx_power_dbm`) atau mW (`tx_power_mw`); isi salah satu saja
- `rssi` paket dihitung dengan offset yang berbeda untuk band LF (< 525 MHz) dan HF

---

## Parameter yang bisa disesuaikan

Parameter diatur lewat struct `lora_config_t`. Macro `LORA_CONFIG_DEFAULT` mengisi nilai bawaan berikut:

```c
.spi_host = SPI2_HOST,
.spi_clock_hz = 4000000,
.init_spi_bus = true,
.frequency_hz = 433000000,
.sf = LORA_SF9,
.bw = LORA_BW_125K,
.cr = LORA_CR_4_5,
.preamble_len = 8,
.sync_word = 0x12,
.crc = true,
.header_mode = LORA_HEADER_EXPLICIT,
.implicit_payload_len = 16,
.invert_iq = false,
.tx_power_dbm = 14,
.tx_power_mw = 0,
.pa_pin = LORA_PA_BOOST,
.pa_ramp = LORA_PA_RAMP_40US,
.ocp_ma = 100,
.lna_gain = LORA_LNA_AUTO,
.lna_boost_hf = false,
.ldro = LORA_LDRO_AUTO,
.rx_timeout_symbols = 100,
.keep_crc_error_packets = false,
```

Batas nilai yang diterima:

```text
frequency_hz        137000000 .. 1020000000
sf                  SF6 .. SF12
bw                  7.8 kHz .. 500 kHz
cr                  4/5 .. 4/8
preamble_len        6 .. 65535
spi_clock_hz        1 .. 10000000
ocp_ma              45 .. 240 (0 = OCP mati)
rx_timeout_symbols  4 .. 1023
```

Parameter radio (frekuensi, SF, BW, CR, preamble, sync word, CRC, mode header, dan IQ) harus sama di pemancar dan penerima. Gunakan `sync_word = 0x12` untuk jaringan privat dan `0x34` untuk LoRaWAN.

Anda bisa mengubah nilai-nilai ini sesuai rencana hardware Anda.

---

## Troubleshooting

### `lora_begin()` mengembalikan `ESP_ERR_NOT_FOUND`
- Cek wiring MOSI, MISO, SCK, dan NSS
- Pastikan catu 3.3V cukup stabil, karena modul bisa gagal saat TX jika catu lemah
- Pastikan pin RST benar, atau pakai `LORA_PIN_UNUSED` jika tidak disambung
- Cek log serial: versi chip yang terbaca seharusnya `0x12`

### Paket tidak pernah diterima
- Pastikan frekuensi, SF, BW, CR, preamble, sync word, CRC, mode header, dan IQ sama di TX dan RX
- Pastikan antena terpasang sebelum mengirim
- Pastikan frekuensi modul sesuai (Ra-02 untuk 433 MHz atau varian lain)
- Gunakan `lora_print_config()` di kedua sisi untuk membandingkan konfigurasi

### `ESP_ERR_INVALID_CRC`
- Sinyal terlalu lemah atau ada interferensi, coba SF lebih tinggi atau pindah ke kanal yang lebih sepi dengan `lora_scan_print()`
- Setel `keep_crc_error_packets = true` jika ingin tetap menerima paket dengan CRC salah

### `ESP_ERR_INVALID_STATE`
- `lora_receive()`, `lora_receive_single()`, `lora_channel_busy()`, `lora_sleep()`, atau `lora_standby()` dipanggil saat `lora_start_receive()` aktif; panggil `lora_stop_receive()` dulu
- `lora_set_header_mode()` ke explicit saat SF6 tidak diizinkan

### `ESP_ERR_INVALID_SIZE` saat mengirim
- Payload kosong atau lebih dari 255 byte
- Pada mode header implicit, panjang payload harus sama dengan `implicit_payload_len`

### Pengiriman lambat
- Cek airtime dengan `lora_get_airtime_ms()`; SF tinggi dan BW kecil membuat paket sangat lama di udara

---

## Ringkasan cepat

```c
lora_config_t cfg = LORA_CONFIG_DEFAULT(MOSI, MISO, SCK, NSS, RST, DIO0);
lora_t *radio;
lora_begin(&cfg, &radio);

lora_send_string(radio, "halo");

lora_packet_t pkt;
lora_receive(radio, &pkt, 5000);
```