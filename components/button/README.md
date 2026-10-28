# Button Library (GPIO) untuk ESP32

Library ringan untuk mendeteksi tombol pada ESP32 yang kompatibel dengan ESP-IDF 6.x.

Fitur utama:

- deteksi jumlah ketukan (tap count)
- deteksi lama tekan (hold)
- banyak listener pada pin yang sama
- callback dijalankan di task internal, bukan dari ISR
- pull-up/pull-down internal dan polarity aktif rendah/tinggi bisa dikonfigurasi
- parameter global bisa diatur lewat `menuconfig`

---

## Struktur komponen

```text
components/
└── button/
    ├── CMakeLists.txt
    ├── Kconfig
    ├── README.md
    ├── include/
    │   └── button.h
    └── src/
        └── button.c
```

Catatan: nama file source yang dipakai adalah `button.c`, sedangkan header utamanya adalah `button.h`.

---

## Instalasi

Letakkan folder `button` di dalam folder `components/` project ESP-IDF Anda.

Contoh struktur project:

```text
my_project/
├── CMakeLists.txt
├── main/
│   └── main.c
└── components/
    └── button/
        ├── CMakeLists.txt
        ├── Kconfig
        ├── include/
        │   └── button.h
        └── src/
            └── button.c
```

Pastikan komponen terdaftar oleh `idf_component_register()` dalam `components/button/CMakeLists.txt`.

---

## Wiring tombol

Peta pin default yang dipakai library:

- tidak ada pin default, pin ditentukan lewat parameter `pin`
- polarity default = aktif LOW (`active_high = false`)
- pull internal default = aktif (`no_internal_pull = false`)

Koneksi umum (aktif LOW):

```text
ESP32        TOMBOL
--------------------------
GPIOx   <-> Kaki 1 tombol
GND     <-> Kaki 2 tombol
```

Koneksi alternatif (aktif HIGH):

```text
ESP32        TOMBOL
--------------------------
GPIOx   <-> Kaki 1 tombol
3.3V    <-> Kaki 2 tombol
```

> Gunakan `.active_high = true` untuk wiring ke VCC. Jika `.no_internal_pull = true`, sediakan resistor pull eksternal sendiri.

---

## API

Header utama:

```c
#include "button.h"
```

### Fungsi yang tersedia

```c
button_handle_t button_on_tap(gpio_num_t pin, uint8_t tap_count,
                              button_tap_cb_t cb, void *user_data,
                              bool active_high);
esp_err_t button_tap_add(const button_tap_config_t *cfg, button_handle_t *out_handle);

button_handle_t button_on_hold(gpio_num_t pin, uint32_t hold_ms,
                               button_hold_cb_t cb, void *user_data,
                               bool active_high);
esp_err_t button_hold_add(const button_hold_config_t *cfg, button_handle_t *out_handle);

esp_err_t button_remove(button_handle_t handle);
```

### Tipe callback

```c
typedef void (*button_tap_cb_t)(gpio_num_t pin, uint8_t tap_count, void *user_data);
typedef void (*button_hold_cb_t)(gpio_num_t pin, uint32_t duration_ms, void *user_data);
```

### Struktur konfigurasi

```c
typedef struct {
    gpio_num_t pin;
    uint8_t tap_count;
    button_tap_cb_t callback;
    void *user_data;
    uint32_t max_press_ms;
    uint32_t gap_ms;
    bool active_high;
    bool no_internal_pull;
} button_tap_config_t;

typedef enum {
    BUTTON_HOLD_ON_THRESHOLD = 0,
    BUTTON_HOLD_ON_RELEASE,
} button_hold_mode_t;

typedef struct {
    gpio_num_t pin;
    uint32_t hold_ms;
    button_hold_cb_t callback;
    void *user_data;
    button_hold_mode_t mode;
    bool active_high;
    bool no_internal_pull;
} button_hold_config_t;
```

### Penjelasan

#### `button_on_tap(pin, tap_count, cb, user_data, active_high)`
Versi singkat untuk menambah listener tap dengan parameter default (`max_press_ms` = 400, `gap_ms` = 300). Mengembalikan handle listener, atau `NULL` jika gagal.

#### `button_tap_add(cfg, out_handle)`
Menambah listener tap dengan konfigurasi lengkap. Callback dipanggil setelah urutan ketukan selesai dan jumlahnya sama dengan `tap_count`.

- `max_press_ms` = waktu maksimal satu tekanan dianggap sebagai satu ketukan; jika lebih lama, siklus tap dibatalkan
- `gap_ms` = jeda maksimum antar ketukan; jika tidak ada tekanan baru dalam waktu ini, urutan tap dianggap selesai

#### `button_on_hold(pin, hold_ms, cb, user_data, active_high)`
Versi singkat untuk menambah listener hold dengan mode `BUTTON_HOLD_ON_THRESHOLD`. Mengembalikan handle listener, atau `NULL` jika gagal.

#### `button_hold_add(cfg, out_handle)`
Menambah listener hold dengan konfigurasi lengkap.

- `hold_ms` = durasi minimal agar event hold terpicu
- `mode`:
  - `BUTTON_HOLD_ON_THRESHOLD` : callback dipanggil saat threshold tercapai, tombol masih ditekan
  - `BUTTON_HOLD_ON_RELEASE` : callback dipanggil saat tombol dilepas, jika durasi tekan >= `hold_ms`

#### `button_remove(handle)`
Menghapus listener. Aman dipanggil dari dalam callback.

#### `active_high` dan `no_internal_pull`

- `active_high = false` (default): tombol aktif LOW, biasanya terhubung ke GND
- `active_high = true`: tombol aktif HIGH, biasanya terhubung ke VCC
- `no_internal_pull = false` (default): memakai pull-up/pull-down internal sesuai polarity
- `no_internal_pull = true`: tanpa pull internal, resistor eksternal harus disediakan

---

## Contoh penggunaan

```c
#include <stdio.h>
#include "button.h"

static void on_double_tap(gpio_num_t pin, uint8_t tap_count, void *user_data)
{
    printf("Pin GPIO%d : %d tap detected\n", pin, tap_count);
}

void app_main(void)
{
    button_tap_config_t cfg = {
        .pin = GPIO_NUM_0,
        .tap_count = 2,
        .callback = on_double_tap,
        .user_data = NULL,
        .max_press_ms = 400,
        .gap_ms = 300,
        .active_high = false,
        .no_internal_pull = false,
    };

    button_handle_t handle = NULL;
    esp_err_t err = button_tap_add(&cfg, &handle);
    if (err != ESP_OK) {
        printf("Gagal menambah listener tap: %s\n", esp_err_to_name(err));
    }
}
```

Contoh lain dengan deteksi hold 2 detik:

```c
#include <stdio.h>
#include "button.h"

static void on_hold(gpio_num_t pin, uint32_t duration_ms, void *user_data)
{
    printf("Tombol GPIO%d ditekan selama %lu ms\n", pin, (unsigned long)duration_ms);
}

void app_main(void)
{
    button_hold_config_t cfg = {
        .pin = GPIO_NUM_4,
        .hold_ms = 2000,
        .callback = on_hold,
        .user_data = NULL,
        .mode = BUTTON_HOLD_ON_THRESHOLD,
        .active_high = false,
        .no_internal_pull = false,
    };

    button_handle_t handle = NULL;
    esp_err_t err = button_hold_add(&cfg, &handle);
    if (err != ESP_OK) {
        printf("Gagal menambah listener hold: %s\n", esp_err_to_name(err));
    }
}
```

Versi singkat:

```c
button_on_tap(GPIO_NUM_0, 2, on_double_tap, NULL, false);
button_on_hold(GPIO_NUM_4, 2000, on_hold, NULL, false);
```

---

## Catatan implementasi

Library ini memakai satu task internal untuk memproses semua listener, sehingga semua callback dijalankan di satu tempat dan aman untuk log serta komunikasi RTOS.

Beberapa aspek penting:

- listener disimpan di array internal dan dibatasi oleh `BUTTON_MAX_LISTENERS`
- debounce dilakukan sebelum event diproses
- callback dipanggil di luar lock, sehingga `button_remove()` aman dipanggil dari dalam callback
- satu pin bisa dipakai banyak listener sekaligus

---

## Parameter yang bisa disesuaikan

Di file `src/button.c` terdapat definisi berikut:

```c
#define MAX_LISTENERS       CONFIG_BUTTON_MAX_LISTENERS
#define DEBOUNCE_MS         CONFIG_BUTTON_DEBOUNCE_MS
#define DEFAULT_MAX_PRESS   400
#define DEFAULT_GAP_MS      300
```

Nilai `CONFIG_*` diatur lewat `menuconfig`:

```text
Component config -> Button configuration
```

Opsi dan nilai default:

```text
BUTTON_MAX_LISTENERS     = 8     (jumlah maksimum listener)
BUTTON_DEBOUNCE_MS       = 30    (waktu debounce, ms)
BUTTON_POLL_INTERVAL_MS  = 20    (interval polling GPIO, ms)
BUTTON_TASK_STACK_SIZE   = 4096  (ukuran stack task internal)
BUTTON_TASK_PRIORITY     = 5     (prioritas task internal)
```

Anda bisa mengubah nilai-nilai ini sesuai rencana hardware Anda.

---

## Troubleshooting

### Callback tidak pernah dipanggil
- Pastikan pin benar dan valid
- Pastikan `active_high` sesuai dengan wiring
- Pastikan tidak ada resistor pull yang bertentangan dengan logika library
- Periksa apakah `BUTTON_MAX_LISTENERS` masih cukup

### Event tap terlalu sering atau terlambat
- Sesuaikan `BUTTON_DEBOUNCE_MS`
- Sesuaikan `max_press_ms` dan `gap_ms`
- Pastikan sinyal tombol tidak terlalu noise

### Listener penuh
- Tingkatkan nilai `BUTTON_MAX_LISTENERS` pada `menuconfig`

---

## Ringkasan cepat

```c
button_tap_config_t tap_cfg = {
    .pin = GPIO_NUM_0,
    .tap_count = 2,
    .callback = my_tap_cb,
    .active_high = false,
};

button_hold_config_t hold_cfg = {
    .pin = GPIO_NUM_4,
    .hold_ms = 2000,
    .callback = my_hold_cb,
    .mode = BUTTON_HOLD_ON_THRESHOLD,
};

button_tap_add(&tap_cfg, NULL);
button_hold_add(&hold_cfg, NULL);
```