/* Simulator controls: what sim_main (keys, options) can do to the stubs */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* bsp_sim.c: the window sim_main created on the main thread (SDL needs that on macOS);
 * bsp_display_start_with_config returns it */
void sim_bsp_set_display(lv_display_t *disp);

/* imu_shake_sim.c: the next imu_shake_take() returns true */
void sim_shake(void);

/* matter_dev_sim.c: queue a take (on) / undo request from Home (main unit only: a node has no
 * dose accessories); false if refused */
bool sim_home_request(uint8_t uid, bool on);

/* node_sync_sim.c: node_sync_connected() (node) / one synced node (main); returns the new value */
bool sim_node_toggle(void);

#ifdef __cplusplus
}
#endif
