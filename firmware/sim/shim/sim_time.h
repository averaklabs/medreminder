/* Simulator clock, force-included in main/ sources: time() becomes sim_time(), the real clock plus
 * an offset the simulator moves (keys T, Shift+T, D; --at). Declared before <time.h> so time.h's
 * own prototype of time() is renamed too. esp_timer_get_time stays real. */
#pragma once
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

time_t sim_time(time_t *t);
#define time(t) sim_time(t)

/* Simulator controls (sim_time.c) */
void sim_time_set(time_t t);     /* the wall clock reads t now */
void sim_time_add(long seconds); /* move the wall clock */

#ifdef __cplusplus
}
#endif
