/* Simulator: nvs_flash_init is a no-op (sim_nvs_init sets the folder) */
#pragma once
#include "esp_err.h"

static inline esp_err_t nvs_flash_init(void) { return ESP_OK; }
