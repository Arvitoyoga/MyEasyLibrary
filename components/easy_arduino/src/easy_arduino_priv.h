#pragma once

/* Header internal: tidak untuk dipakai langsung oleh aplikasi. */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Lepaskan channel LEDC (PWM atau tone) yang sedang memakai pin ini.
 * Return true jika ada channel yang dilepas. Tidak mengubah mode GPIO;
 * pemanggil yang mengurusnya (pinMode() memanggil gpio_reset_pin() sesudahnya).
 */
bool easy_pwm_release_pin(int gpio);

#ifdef __cplusplus
}
#endif