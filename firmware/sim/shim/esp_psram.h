/* Simulator: esp_psram_get_size (0 on boards without PSRAM, as on the C6) */
#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t esp_psram_get_size(void);

#ifdef __cplusplus
}
#endif
