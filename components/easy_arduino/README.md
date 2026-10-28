# easy_arduino (API ala Arduino) untuk ESP32

Library API gaya Arduino (`pinMode`, `digitalWrite`, `analogRead`, `analogWrite`, `attachInterrupt`, dan lainnya) untuk ESP-IDF 5.2 ke atas, termasuk ESP-IDF 6.x. Dibuat sebagai komponen murni C tanpa Arduino core.

Fitur utama:

- digital I/O: `pinMode`, `digitalWrite`, `digitalRead`, `digitalToggle`
- interrupt: `attachInterrupt`, `attachInterruptArg`, `detachInterrupt`, aktif/nonaktif per pin
- ADC: `analogRead`, rata-rata beberapa sampel, tegangan terkalibrasi (mV), atenuasi, dan resolusi yang bisa diatur
- PWM (LEDC): `analogWrite` dengan frekuensi dan resolusi yang bisa diatur
- `tone()` / `noTone()` dengan durasi opsional
- waktu: `delay`, `delayMicroseconds`, `millis`, `micros`, versi 64 bit tanpa overflow
- angka acak: hardware RNG atau deterministik lewat `randomSeed()`
- utilitas: `pulseIn`, `shiftIn`, `shiftOut`, `map`, `mapFloat`, `constrain`, makro `bit*`
- critical section global: `noInterrupts()` dan `interrupts()`

---

## Struktur komponen

```text
components/
└── easy_arduino/
    ├── CMakeLists.txt
    ├── README.md
    ├── include/
    │   └── easy_arduino.h
    └── src/
        ├── easy_arduino_priv.h
        ├── easy_arduino_digital.c
        ├── easy_arduino_interrupt.c
        └── easy_arduino_analog.c
```

Catatan: header utamanya adalah `easy_arduino.h`, sedangkan source dibagi tiga: `easy_arduino_digital.c` (digital, waktu, acak, utilitas), `easy_arduino_interrupt.c`, dan `easy_arduino_analog.c` (ADC, PWM, tone). `easy_arduino_priv.h` hanya dipakai internal.

---

## Instalasi

Letakkan folder `easy_arduino` di dalam folder `components/` project ESP-IDF Anda.

Contoh struktur project:

```text
my_project/
├── CMakeLists.txt
├── main/
│   ├── CMakeLists.txt
│   └── main.c
└── components/
    └── easy_arduino/
        ├── CMakeLists.txt
        ├── include/
        │   └── easy_arduino.h
        └── src/
            ├── easy_arduino_priv.h
            ├── easy_arduino_digital.c
            ├── easy_arduino_interrupt.c
            └── easy_arduino_analog.c
```

Pastikan komponen terdaftar oleh `idf_component_register()` dalam `components/easy_arduino/CMakeLists.txt`, lalu tambahkan di `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES easy_arduino)
```

Jika sebelumnya memakai komponen `easy_gpio`:

- hapus folder `components/easy_gpio/`
- ganti `#include "easy_gpio.h"` menjadi `#include "easy_arduino.h"`
- ganti `REQUIRES easy_gpio` menjadi `REQUIRES easy_arduino`
- jalankan `idf.py fullclean` sebelum build lagi

---

## Wiring

Library ini tidak punya pin default. Semua pin ditentukan lewat argumen fungsi. Contoh koneksi umum:

```text
ESP32            KOMPONEN
--------------------------
GPIO2   ---->    LED (+ resistor) ---- GND      (digitalWrite / analogWrite)
GPIO0   <----    Tombol ---- GND                (INPUT_PULLUP)
GPIO34  <----    Output sensor analog / pot     (analogRead)
GPIO25  ---->    Buzzer ---- GND                (tone)
```

> Tidak semua GPIO bisa dipakai untuk semua fungsi. Pin hanya-input (misalnya GPIO34..39 pada ESP32) tidak bisa untuk OUTPUT, PWM, atau tone. `analogRead()` hanya bekerja di pin yang tersambung ke ADC. Library mengembalikan error dan mencetak log jika pin tidak cocok.

---

## API

Header utama:

```c
#include "easy_arduino.h"
```

### Fungsi yang tersedia

```c
/* Digital */
esp_err_t pinMode(uint8_t pin, uint8_t mode);
void      digitalWrite(uint8_t pin, uint8_t val);
int       digitalRead(uint8_t pin);
void      digitalToggle(uint8_t pin);

/* Interrupt */
esp_err_t attachInterrupt(uint8_t pin, easy_isr_t callback, uint8_t mode);
esp_err_t attachInterruptArg(uint8_t pin, easy_isr_arg_t callback, void *arg, uint8_t mode);
esp_err_t detachInterrupt(uint8_t pin);
esp_err_t disablePinInterrupt(uint8_t pin);
esp_err_t enablePinInterrupt(uint8_t pin);
void      noInterrupts(void);
void      interrupts(void);

/* Analog (ADC) */
esp_err_t analogSetAttenuation(uint8_t atten);
esp_err_t analogReadResolution(uint8_t bits);
int       analogRead(uint8_t pin);
int       analogReadAverage(uint8_t pin, uint16_t samples);
int       analogReadMilliVolts(uint8_t pin);

/* PWM */
esp_err_t analogWriteFrequency(uint32_t hz);
esp_err_t analogWriteResolution(uint8_t bits);
esp_err_t analogWrite(uint8_t pin, uint32_t value);
esp_err_t analogWriteStop(uint8_t pin);

/* Suara */
esp_err_t tone(uint8_t pin, uint32_t frequency, uint32_t duration_ms);
esp_err_t noTone(uint8_t pin);

/* Waktu */
void      delay(uint32_t ms);
void      delayMicroseconds(uint32_t us);
uint32_t  millis(void);
uint32_t  micros(void);
uint64_t  millis64(void);
uint64_t  micros64(void);
void      yield(void);

/* Acak */
void      randomSeed(uint32_t seed);
uint32_t  randomInt(uint32_t upper);
long      randomRange(long lo, long hi);

/* Utilitas */
uint32_t  pulseIn(uint8_t pin, uint8_t state, uint32_t timeout_us);
void      shiftOut(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder, uint8_t val);
uint8_t   shiftIn(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder);
long      map(long x, long in_min, long in_max, long out_min, long out_max);
float     mapFloat(float x, float in_min, float in_max, float out_min, float out_max);
```

Makro tambahan: `constrain`, `sq`, `radians`, `degrees`, `lowByte`, `highByte`, `bitRead`, `bitSet`, `bitClear`, `bitWrite`, `digitalPinToInterrupt`, dan `min`/`max` (hanya di C). Konstanta: `PI`, `HALF_PI`, `TWO_PI`, `DEG_TO_RAD`, `RAD_TO_DEG`.

### Penjelasan

#### `pinMode(pin, mode)`
Mengatur mode pin: `INPUT`, `OUTPUT`, `INPUT_PULLUP`, `INPUT_PULLDOWN`, atau `OUTPUT_OPEN_DRAIN`. Mode `OUTPUT` memakai `INPUT_OUTPUT` sehingga `digitalRead()` dan `digitalToggle()` tetap bisa dipakai. Jika pin sedang dipakai PWM atau tone, channel-nya dilepas dulu.

#### `digitalWrite()`, `digitalRead()`, `digitalToggle()`
Menulis, membaca, dan membalik level pin. Panggil `pinMode()` lebih dulu.

#### `attachInterrupt(pin, callback, mode)` dan `attachInterruptArg(...)`
Memasang interrupt dengan mode `RISING`, `FALLING`, atau `CHANGE`. Versi `Arg` meneruskan pointer `arg` ke callback. Callback berjalan di konteks ISR: singkat, tanpa `delay()`, tanpa `printf`, dan sebaiknya diberi `IRAM_ATTR`. Variabel yang dibagi dengan task harus `volatile`.

#### `detachInterrupt(pin)`, `disablePinInterrupt(pin)`, `enablePinInterrupt(pin)`
`detachInterrupt()` melepas handler sepenuhnya. `disablePinInterrupt()` dan `enablePinInterrupt()` hanya mematikan dan menyalakan interrupt tanpa melepas handler. `enablePinInterrupt()` mengembalikan `ESP_ERR_INVALID_STATE` jika belum ada handler.

#### `noInterrupts()` dan `interrupts()`
Critical section global berbasis spinlock FreeRTOS. Pasangkan setiap `noInterrupts()` dengan satu `interrupts()`, dan jangan memanggil `delay()` atau fungsi blocking di antaranya.

#### `analogSetAttenuation(atten)`
Mengatur atenuasi ADC untuk semua pin: `ATTEN_0DB`, `ATTEN_2_5DB`, `ATTEN_6DB`, atau `ATTEN_12DB` (default, rentang kira-kira 0 sampai 3.1 V). Harus dipanggil sebelum `analogRead()` pertama.

#### `analogReadResolution(bits)`
Mengatur resolusi hasil `analogRead()` (1..16 bit). Nilai diskalakan lewat software dari resolusi hardware (12 bit pada kebanyakan chip), sehingga boleh dipanggil kapan saja.

#### `analogRead(pin)` dan `analogReadAverage(pin, samples)`
Membaca nilai ADC. `analogReadAverage()` merata-ratakan 1..256 pembacaan untuk meredam noise. Keduanya mengembalikan `-1` jika gagal atau pin bukan pin ADC.

#### `analogReadMilliVolts(pin)`
Membaca tegangan terkalibrasi dalam mV. Mengembalikan `-1` jika gagal atau kalibrasi tidak tersedia di chip.

#### `analogWrite(pin, value)`
Mengeluarkan PWM lewat LEDC. `value` berkisar 0 sampai (2^resolusi - 1), default 8 bit (0..255) pada 5000 Hz.

#### `analogWriteFrequency(hz)` dan `analogWriteResolution(bits)`
Mengubah frekuensi dan resolusi untuk semua pin PWM (satu timer dipakai bersama). Duty pin yang sedang aktif diskalakan ulang agar persentasenya tetap sama. Kombinasi frekuensi dan resolusi yang tidak valid ditolak dan nilai lama dikembalikan.

#### `analogWriteStop(pin)`
Menghentikan PWM di pin dan melepas channel-nya. Setelah ini panggil `pinMode()` lagi.

#### `tone(pin, frequency, duration_ms)` dan `noTone(pin)`
Membunyikan nada persegi dengan duty 50%. `duration_ms = 0` berarti terus-menerus sampai `noTone()`. Hanya satu nada aktif sekaligus, `tone()` baru menggantikan yang lama. Setelah nada berhenti, pin menjadi OUTPUT LOW. Tone memakai timer LEDC terpisah dari PWM `analogWrite()`, tetapi berbagi pool channel yang sama.

#### `delay()`, `delayMicroseconds()`, `millis()`, `micros()`, `millis64()`, `micros64()`, `yield()`
`delay()` memakai `vTaskDelay` (task lain tetap berjalan), sedangkan `delayMicroseconds()` memakai busy-wait. `millis()` dan `micros()` overflow di 32 bit seperti Arduino, sedangkan versi 64 bit tidak overflow.

#### `randomSeed(seed)`, `randomInt(upper)`, `randomRange(lo, hi)`
Tanpa `randomSeed()`, angka diambil dari RNG hardware ESP32. Setelah `randomSeed()`, urutan menjadi deterministik (berguna untuk tes). `randomInt(n)` menghasilkan 0..n-1 dan `randomRange(lo, hi)` menghasilkan lo..hi-1.

> Nama `random()` sengaja tidak dipakai karena bentrok dengan fungsi `random()` di standard library C.

#### `pulseIn(pin, state, timeout_us)`
Mengukur lebar pulsa dalam mikrodetik dengan busy-wait. Mengembalikan 0 jika timeout. Konstanta `PULSEIN_DEFAULT_TIMEOUT` (1 detik) tersedia sebagai nilai umum.

#### `shiftOut()` dan `shiftIn()`
Mengirim dan menerima satu byte serial dengan bit-banging. `bitOrder` adalah `LSBFIRST` atau `MSBFIRST`.

#### `map()`, `mapFloat()`, `constrain()`
Pemetaan rentang bilangan bulat, pemetaan rentang float, dan pembatas nilai. `map()` dan `mapFloat()` mengembalikan `out_min` jika `in_min == in_max`.

---

## Contoh penggunaan

```c
#include <stdio.h>
#include "easy_arduino.h"

#define LED_PIN 2

void app_main(void)
{
    pinMode(LED_PIN, OUTPUT);

    while (1) {
        digitalWrite(LED_PIN, HIGH);
        delay(500);
        digitalWrite(LED_PIN, LOW);
        delay(500);
    }
}
```

Contoh lain, tombol dengan interrupt:

```c
#include <stdio.h>
#include "esp_attr.h"
#include "easy_arduino.h"

#define BTN_PIN 0

static volatile uint32_t s_count = 0;

static void IRAM_ATTR on_press(void)
{
    s_count++;
}

void app_main(void)
{
    pinMode(BTN_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(BTN_PIN), on_press, FALLING);

    while (1) {
        printf("Tekan: %lu\n", (unsigned long)s_count);
        delay(1000);
    }
}
```

Contoh lain, baca sensor analog dan atur kecerahan LED dengan PWM:

```c
#include <stdio.h>
#include "easy_arduino.h"

#define POT_PIN 34
#define LED_PIN 2

void app_main(void)
{
    analogWriteResolution(10);          /* 0..1023 */
    analogReadResolution(10);

    while (1) {
        int v = analogReadAverage(POT_PIN, 16);
        if (v >= 0) {
            analogWrite(LED_PIN, v);
            printf("ADC=%d  (%d mV)\n", v, analogReadMilliVolts(POT_PIN));
        }
        delay(100);
    }
}
```

Contoh lain, nada buzzer:

```c
tone(25, 1000, 200);    /* 1 kHz selama 200 ms */
delay(300);
tone(25, 2000, 0);      /* terus-menerus */
delay(1000);
noTone(25);
```

---

## Catatan implementasi

Library ini adalah pembungkus tipis di atas driver ESP-IDF: `gpio`, `ledc`, `esp_adc` (oneshot), dan `esp_timer`.

Beberapa aspek penting:

- `pinMode()` memakai `GPIO_MODE_INPUT_OUTPUT` untuk `OUTPUT`, sehingga pin output tetap bisa dibaca
- interrupt memakai satu ISR trampoline dan tabel handler per pin; ISR service GPIO dipasang otomatis sekali saja
- unit dan channel ADC dibuat saat pertama kali dipakai, dan kalibrasi dibuat per channel
- PWM `analogWrite()` memakai `LEDC_TIMER_0` dengan frekuensi dan resolusi yang bisa diatur, sedangkan tone memakai `LEDC_TIMER_1` dengan resolusi tetap 10 bit
- PWM dan tone berbagi pool channel LEDC; jumlah channel mengikuti chip
- `pinMode()` pada pin yang sedang dipakai PWM atau tone otomatis melepas channel-nya
- fungsi-fungsi library tidak thread-safe (sama seperti Arduino); jangan memanggil PWM, tone, atau pengaturan ADC dari beberapa task sekaligus

---

## Parameter yang bisa disesuaikan

Nilai bawaan yang berlaku tanpa konfigurasi tambahan:

```text
Resolusi PWM          8 bit (0..255)
Frekuensi PWM         5000 Hz
Atenuasi ADC          ATTEN_12DB
Resolusi analogRead   resolusi hardware (12 bit pada kebanyakan chip)
Duty tone             50%
```

Di file `src/easy_arduino_analog.c` terdapat definisi berikut:

```c
#define PWM_MODE      LEDC_LOW_SPEED_MODE
#define PWM_TIMER     LEDC_TIMER_0
#define TONE_TIMER    LEDC_TIMER_1
#define TONE_BITS     LEDC_TIMER_10_BIT
```

Anda bisa mengubah nilai-nilai ini sesuai rencana hardware Anda.

---

## Troubleshooting

### Error `Failed to resolve component 'easy_arduino'`
- Nama komponen mengikuti nama **folder**, pastikan foldernya `components/easy_arduino/`
- Pastikan `REQUIRES easy_arduino` di `main/CMakeLists.txt`
- Jalankan `idf.py fullclean`, lalu build ulang

### `analogRead()` mengembalikan -1
- Pastikan pin tersambung ke ADC (cek log: "GPIO bukan pin ADC")
- Pada ESP32, ADC2 tidak bisa dipakai saat Wi-Fi menyala; pindah ke pin ADC1
- `analogSetAttenuation()` harus dipanggil sebelum `analogRead()` pertama

### `analogReadMilliVolts()` mengembalikan -1
- Kalibrasi ADC tidak tersedia atau gagal dibuat di chip ini (lihat log warning)
- Pakai `analogRead()` lalu hitung sendiri sebagai alternatif

### PWM tidak keluar atau frekuensi ditolak
- Kombinasi frekuensi dan resolusi harus valid; frekuensi tinggi membutuhkan resolusi lebih rendah
- Pin hanya-input tidak bisa dipakai sebagai output PWM
- Jika semua channel LEDC terpakai, `analogWrite()` atau `tone()` mengembalikan `ESP_ERR_NO_MEM`; lepaskan dulu dengan `analogWriteStop()`

### `digitalWrite()` tidak berpengaruh di pin yang tadinya PWM
- Panggil `analogWriteStop(pin)` lalu `pinMode(pin, OUTPUT)` sebelum memakai `digitalWrite()`

### Interrupt tidak terpanggil atau reboot
- Panggil `pinMode()` sebelum `attachInterrupt()`
- Jangan memakai `printf`, `delay()`, atau fungsi blocking di callback interrupt
- Beri `IRAM_ATTR` pada callback dan deklarasikan variabel bersama sebagai `volatile`
- Tombol mekanis butuh debounce; hitung selisih `millis()` di callback atau pakai library tombol

### `tone()` mengembalikan error
- Frekuensi tidak bisa dibangkitkan dengan resolusi 10 bit (terlalu rendah atau terlalu tinggi)
- Pin tidak bisa dipakai sebagai output

---

## Ringkasan cepat

```c
pinMode(2, OUTPUT);
digitalWrite(2, HIGH);

pinMode(0, INPUT_PULLUP);
attachInterrupt(0, my_isr, FALLING);

int v = analogRead(34);
analogWrite(2, 128);
tone(25, 1000, 200);

delay(100);
```