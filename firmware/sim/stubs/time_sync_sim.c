/* Simulator clock sync: the device's timezone, and the clock is always valid (sim_time.c) */
#include <stdlib.h>
#include <time.h>

#include <esp_log.h>
#include <sdkconfig.h>

#include "time_sync.h"

static const char *TAG = "time_sync_sim";

void time_sync_start(void)
{
    setenv("TZ", CONFIG_MEDREMINDER_TZ, 1);
    tzset();
    ESP_LOGI(TAG, "TZ %s (the device's), clock valid", CONFIG_MEDREMINDER_TZ);
}

bool time_is_valid(void)
{
    return true;
}
