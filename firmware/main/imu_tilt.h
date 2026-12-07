#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Tilt the node and set it back to take the next dose (QMI8658 accelerometer, see imu_tilt.c).
 * Nodes only; a no-op elsewhere. Start from the BSP init task (after the display: BSP init isn't
 * thread-safe). */
void imu_tilt_start(void);

/* UI task: tilted past the threshold, mid-gesture (show what setting it down will do) */
bool imu_tilt_tilted(void);

/* UI task: true once per completed gesture (tilted, then set back where it was and still) since
 * the last call. The detector doesn't know about doses: the UI decides whether one is due. */
bool imu_tilt_take(void);

#ifdef __cplusplus
}
#endif
