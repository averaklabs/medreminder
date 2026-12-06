/* Simulator BSP (sim/stubs/bsp_sim.c): an SDL window at the layout's size via LVGL's SDL driver.
 * Capabilities and the API as in boards/c6_round (ROUND) and boards/c5_waveshare (RECT). */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_lv_adapter.h"
#include "lvgl.h"
#include "sdkconfig.h"

#if defined(SIM_LAYOUT_ROUND) /* esp32_c6_lcd_1_28 */
#define BSP_CAPS_DISPLAY 1
#define BSP_CAPS_TOUCH 0
#define BSP_CAPS_BUTTONS 1
#define BSP_CAPS_AUDIO 0
#define BSP_CAPS_AUDIO_SPEAKER 0
#define BSP_CAPS_AUDIO_MIC 0
#define BSP_CAPS_SDCARD 0
#define BSP_CAPS_IMU 1
#define BSP_CAPS_RTC 1
#define BSP_LCD_H_RES (240)
#define BSP_LCD_V_RES (240)
#define BSP_LCD_ROTATION ESP_LV_ADAPTER_ROTATE_0
#else /* esp32_c5_touch_lcd_2_8: portrait panel, rotated 90 to 320x240 */
#define BSP_CAPS_DISPLAY 1
#define BSP_CAPS_TOUCH 1
#define BSP_CAPS_BUTTONS 1
#define BSP_CAPS_AUDIO 1
#define BSP_CAPS_AUDIO_SPEAKER 1
#define BSP_CAPS_AUDIO_MIC 1
#define BSP_CAPS_SDCARD 1
#define BSP_CAPS_IMU 1
#define BSP_CAPS_CAMERA 0
#define BSP_LCD_H_RES 240
#define BSP_LCD_V_RES 320
#define BSP_LCD_ROTATION ESP_LV_ADAPTER_ROTATE_90
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef void *i2c_master_bus_handle_t;

typedef struct {
    esp_lv_adapter_config_t lv_adapter_cfg;
    esp_lv_adapter_rotation_t rotation;
    esp_lv_adapter_tear_avoid_mode_t tear_avoid_mode;
} bsp_display_cfg_t;

esp_err_t bsp_i2c_init(void);
i2c_master_bus_handle_t bsp_i2c_get_handle(void); /* NULL */

lv_display_t *bsp_display_start_with_config(const bsp_display_cfg_t *cfg);
lv_display_t *bsp_display_get(void);
esp_err_t bsp_display_show(void);
bool bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);

esp_err_t bsp_display_brightness_set(int percent);
int bsp_display_brightness_get(void);

#ifdef __cplusplus
}
#endif
