/* Simulator: esp_timer_get_time is real monotonic time (not the adjustable wall clock) */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int64_t esp_timer_get_time(void); /* microseconds since start */

#ifdef __cplusplus
}
#endif
