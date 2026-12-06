/* Simulator BSP: the display is LVGL's SDL window, created by sim_main on the main thread.
 * Brightness dims an overlay on LVGL's system layer (0% = black, like the backlight off). The round
 * layout gets a black mask outside the 240px circle, like the GC9A01's glass. */
#include <stdio.h>

#include <esp_log.h>

#include "bsp/esp-bsp.h"
#include "sim_ctl.h"

static const char *TAG = "bsp_sim";

static lv_display_t *s_disp;
static lv_obj_t *s_dim;
static int s_brightness = 100;

void sim_bsp_set_display(lv_display_t *disp)
{
    s_disp = disp;
}

esp_err_t bsp_i2c_init(void)
{
    return ESP_OK;
}

i2c_master_bus_handle_t bsp_i2c_get_handle(void)
{
    return NULL;
}

/* On the system layer, above every screen and the top layer; never takes input */
static lv_obj_t *sys_overlay(void)
{
    lv_obj_t *o = lv_obj_create(lv_display_get_layer_sys(s_disp));
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_FLOATING);
    return o;
}

static void apply_brightness(void)
{
    if (!s_dim) {
        return;
    }
    lv_obj_set_style_bg_opa(s_dim, (lv_opa_t)((100 - s_brightness) * 255 / 100), 0);
}

lv_display_t *bsp_display_start_with_config(const bsp_display_cfg_t *cfg)
{
    (void)cfg;
    if (!s_disp) {
        ESP_LOGE(TAG, "no display: sim_main must create the window first");
        return NULL;
    }
    lv_lock();
    s_dim = sys_overlay();
    lv_obj_set_size(s_dim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_dim, lv_color_black(), 0);
    apply_brightness();
#if defined(SIM_LAYOUT_ROUND)
    /* A ring wide enough to cover the corners: diameter 240 + 2 * 60, border 60 */
    lv_obj_t *mask = sys_overlay();
    lv_obj_set_size(mask, BSP_LCD_H_RES + 120, BSP_LCD_V_RES + 120);
    lv_obj_set_pos(mask, -60, -60);
    lv_obj_set_style_radius(mask, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(mask, 60, 0);
    lv_obj_set_style_border_color(mask, lv_color_black(), 0);
    lv_obj_set_style_border_opa(mask, LV_OPA_COVER, 0);
#endif
    lv_unlock();
    return s_disp;
}

lv_display_t *bsp_display_get(void)
{
    return s_disp;
}

esp_err_t bsp_display_show(void)
{
    return ESP_OK;
}

bool bsp_display_lock(uint32_t timeout_ms)
{
    (void)timeout_ms;
    lv_lock();
    return true;
}

void bsp_display_unlock(void)
{
    lv_unlock();
}

esp_err_t bsp_display_brightness_set(int percent)
{
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    if (percent != s_brightness) {
        ESP_LOGI(TAG, "brightness %d%%", percent);
    }
    s_brightness = percent;
    lv_lock();
    apply_brightness();
    lv_unlock();
    return ESP_OK;
}

int bsp_display_brightness_get(void)
{
    return s_brightness;
}
