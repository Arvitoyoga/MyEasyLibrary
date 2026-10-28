#pragma once

/*
 * easy_arduino - API ala Arduino untuk ESP-IDF (v5.2+ / v6.x)
 *
 *  Digital   : pinMode, digitalWrite, digitalRead, digitalToggle
 *  Interrupt : attachInterrupt, attachInterruptArg, detachInterrupt,
 *              enablePinInterrupt, disablePinInterrupt,
 *              noInterrupts, interrupts
 *  Analog    : analogRead, analogReadAverage, analogReadMilliVolts,
 *              analogReadResolution, analogSetAttenuation
 *  PWM       : analogWrite, analogWriteFrequency, analogWriteResolution,
 *              analogWriteStop
 *  Suara     : tone, noTone
 *  Waktu     : delay, delayMicroseconds, millis, micros, millis64, micros64, yield
 *  Acak      : randomSeed, randomInt, randomRange
 *  Utilitas  : pulseIn, shiftIn, shiftOut, map, mapFloat, constrain,
 *              bitRead/bitSet/bitClear/bitWrite, lowByte, highByte, sq,
 *              radians, degrees
 */

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- Konstanta */

#ifndef PI
#define PI          3.1415926535897932384626433832795
#endif
#ifndef HALF_PI
#define HALF_PI     1.5707963267948966192313216916398
#endif
#ifndef TWO_PI
#define TWO_PI      6.283185307179586476925286766559
#endif
#ifndef DEG_TO_RAD
#define DEG_TO_RAD  0.017453292519943295769236907684886
#endif
#ifndef RAD_TO_DEG
#define RAD_TO_DEG  57.295779513082320876798154814105
#endif

/* ---------------------------------------------------------------- Digital */

#define LOW   0
#define HIGH  1

#define INPUT              0
#define OUTPUT             1
#define INPUT_PULLUP       2
#define INPUT_PULLDOWN     3
#define OUTPUT_OPEN_DRAIN  4

/* Atur mode pin. Panggil sebelum pin dipakai.
 * Jika pin sedang dipakai PWM / tone, PWM / tone di pin itu dihentikan dulu. */
esp_err_t pinMode(uint8_t pin, uint8_t mode);

void digitalWrite(uint8_t pin, uint8_t val);
int  digitalRead(uint8_t pin);
void digitalToggle(uint8_t pin);

/* -------------------------------------------------------------- Interrupt */

#define RISING   1
#define FALLING  2
#define CHANGE   3

/* Di ESP32 nomor interrupt = nomor GPIO. */
#define digitalPinToInterrupt(p)  (p)

typedef void (*easy_isr_t)(void);
typedef void (*easy_isr_arg_t)(void *arg);

/*
 * Pasang interrupt pada pin. Panggil pinMode() lebih dulu (INPUT / INPUT_PULLUP).
 * Fungsi callback berjalan di konteks ISR: singkat, tanpa delay(), tanpa printf,
 * dan sebaiknya diberi IRAM_ATTR. Variabel yang dibagi dengan task harus volatile.
 */
esp_err_t attachInterrupt(uint8_t pin, easy_isr_t callback, uint8_t mode);
esp_err_t attachInterruptArg(uint8_t pin, easy_isr_arg_t callback, void *arg, uint8_t mode);
esp_err_t detachInterrupt(uint8_t pin);

/* Matikan / nyalakan sementara interrupt satu pin tanpa melepas handler-nya. */
esp_err_t disablePinInterrupt(uint8_t pin);
esp_err_t enablePinInterrupt(uint8_t pin);

/* Critical section global (spinlock FreeRTOS). Pasangkan setiap noInterrupts()
 * dengan satu interrupts(). Jangan memanggil delay() / fungsi blocking di antaranya. */
void noInterrupts(void);
void interrupts(void);

/* ----------------------------------------------------------------- Analog */

/* Atenuasi ADC (menentukan rentang tegangan input, kira-kira):
 *   ATTEN_0DB   ~ 0 - 0.95 V    ATTEN_2_5DB ~ 0 - 1.25 V
 *   ATTEN_6DB   ~ 0 - 1.75 V    ATTEN_12DB  ~ 0 - 3.1 V (default)
 */
#define ATTEN_0DB    0
#define ATTEN_2_5DB  1
#define ATTEN_6DB    2
#define ATTEN_12DB   3

/* Atur atenuasi untuk semua pin ADC. Harus dipanggil SEBELUM analogRead pertama. */
esp_err_t analogSetAttenuation(uint8_t atten);

/* Atur resolusi hasil analogRead (1..16 bit, default = resolusi hardware, 12 bit
 * pada kebanyakan chip). Nilai diskalakan lewat software. Boleh dipanggil kapan saja. */
esp_err_t analogReadResolution(uint8_t bits);

/* Baca nilai ADC (default 12 bit: 0..4095). Return -1 jika gagal / pin bukan pin ADC. */
int analogRead(uint8_t pin);

/* Rata-rata dari beberapa pembacaan (samples: 1..256) untuk meredam noise. Return -1 jika gagal. */
int analogReadAverage(uint8_t pin, uint16_t samples);

/* Baca tegangan terkalibrasi dalam mV. Return -1 jika gagal. */
int analogReadMilliVolts(uint8_t pin);

/* -------------------------------------------------------------------- PWM */

/* Frekuensi default 5000 Hz, resolusi default 8 bit (nilai 0..255).
 * Frekuensi & resolusi berlaku untuk SEMUA pin PWM (satu timer dipakai bersama). */
esp_err_t analogWriteFrequency(uint32_t hz);
esp_err_t analogWriteResolution(uint8_t bits);

/* Keluarkan PWM di pin. value: 0 .. (2^resolusi - 1). */
esp_err_t analogWrite(uint8_t pin, uint32_t value);

/* Hentikan PWM di pin dan lepaskan channel-nya. Setelah ini panggil pinMode() lagi. */
esp_err_t analogWriteStop(uint8_t pin);

/* ------------------------------------------------------------------- Suara */

/* Bunyikan nada persegi (duty 50%) di pin. duration_ms = 0 berarti terus-menerus
 * sampai noTone(). Hanya satu nada aktif sekaligus: tone() baru menggantikan yang lama.
 * Memakai satu channel LEDC dan timer terpisah dari PWM analogWrite. */
esp_err_t tone(uint8_t pin, uint32_t frequency, uint32_t duration_ms);

/* Hentikan nada. Pin dibiarkan sebagai OUTPUT LOW. */
esp_err_t noTone(uint8_t pin);

/* ------------------------------------------------------------------ Waktu */

void     delay(uint32_t ms);
void     delayMicroseconds(uint32_t us);
uint32_t millis(void);
uint32_t micros(void);
uint64_t millis64(void);   /* tidak overflow */
uint64_t micros64(void);   /* tidak overflow */
void     yield(void);      /* serahkan CPU ke task lain */

/* ------------------------------------------------------------------- Acak */

/* Tanpa randomSeed(), angka diambil dari RNG hardware ESP32 (acak sungguhan).
 * Setelah randomSeed(seed), urutan menjadi deterministik (berguna untuk tes). */
void randomSeed(uint32_t seed);

/* Angka acak 0 .. upper-1. Return 0 jika upper = 0. */
uint32_t randomInt(uint32_t upper);

/* Angka acak lo .. hi-1. Return lo jika lo >= hi. */
long randomRange(long lo, long hi);

/* -------------------------------------------------------------- Utilitas */

#define LSBFIRST 0
#define MSBFIRST 1

/* Timeout default Arduino untuk pulseIn: 1 detik. */
#define PULSEIN_DEFAULT_TIMEOUT  1000000UL

/* Ukur lebar pulsa (mikrodetik) pada pin. Return 0 jika timeout. Memakai busy-wait. */
uint32_t pulseIn(uint8_t pin, uint8_t state, uint32_t timeout_us);

void    shiftOut(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder, uint8_t val);
uint8_t shiftIn(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder);

#define constrain(amt, low, high) \
    ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))

#define sq(x)        ((x) * (x))
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)

#define lowByte(w)   ((uint8_t)((w) & 0xFF))
#define highByte(w)  ((uint8_t)(((w) >> 8) & 0xFF))

#define bitRead(value, bit)             (((value) >> (bit)) & 0x01)
#define bitSet(value, bit)              ((value) |= (1UL << (bit)))
#define bitClear(value, bit)            ((value) &= ~(1UL << (bit)))
#define bitWrite(value, bit, bitvalue)  ((bitvalue) ? bitSet(value, bit) : bitClear(value, bit))

/* min / max hanya didefinisikan di C. Di C++ pakai std::min / std::max. */
#ifndef __cplusplus
#ifndef min
#define min(a, b)  ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a, b)  ((a) > (b) ? (a) : (b))
#endif
#endif

static inline long map(long x, long in_min, long in_max, long out_min, long out_max)
{
    if (in_max == in_min) {
        return out_min;
    }
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

static inline float mapFloat(float x, float in_min, float in_max, float out_min, float out_max)
{
    if (in_max == in_min) {
        return out_min;
    }
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

#ifdef __cplusplus
}
#endif