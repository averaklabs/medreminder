/* Simulator: the esp_lv_adapter types main/ui.c fills in (the real adapter isn't used) */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ESP_LV_ADAPTER_ROTATE_0 = 0,
    ESP_LV_ADAPTER_ROTATE_90,
    ESP_LV_ADAPTER_ROTATE_180,
    ESP_LV_ADAPTER_ROTATE_270,
} esp_lv_adapter_rotation_t;

typedef enum {
    ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE = 0,
    ESP_LV_ADAPTER_TEAR_AVOID_MODE_DOUBLE_FULL,
    ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_FULL,
    ESP_LV_ADAPTER_TEAR_AVOID_MODE_DOUBLE_DIRECT,
} esp_lv_adapter_tear_avoid_mode_t;

typedef struct {
    int task_priority;
    uint32_t task_stack_size;
    int task_core_id;
    uint32_t tick_period_ms;
    uint32_t task_min_delay_ms;
    uint32_t task_max_delay_ms;
    bool stack_in_psram;
} esp_lv_adapter_config_t;

#define ESP_LV_ADAPTER_DEFAULT_CONFIG()                                                            \
    {                                                                                              \
        .task_priority = 6, .task_stack_size = 8192, .task_core_id = -1, .tick_period_ms = 5,     \
        .task_min_delay_ms = 1, .task_max_delay_ms = 500, .stack_in_psram = false,                \
    }

#ifdef __cplusplus
}
#endif
