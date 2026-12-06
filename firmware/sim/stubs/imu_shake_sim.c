/* Simulator shake: key S arms the next imu_shake_take() */
#include <stdatomic.h>

#include <esp_log.h>

#include "imu_shake.h"
#include "sim_ctl.h"

static const char *TAG = "imu_shake_sim";
static atomic_bool s_shaken;

void imu_shake_start(void)
{
#if defined(SIM_LAYOUT_ROUND)
    ESP_LOGI(TAG, "shake = key S");
#endif
}

bool imu_shake_take(void)
{
    return atomic_exchange(&s_shaken, false);
}

void sim_shake(void)
{
    ESP_LOGI(TAG, "shake");
    atomic_store(&s_shaken, true);
}
