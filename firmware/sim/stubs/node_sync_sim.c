/* Simulator node sync. No mesh: key N flips the link.
 * Node (round): node_sync_connected() is the link; a TAKE (shake) is answered as the main unit
 * would, ~1.5 s later, by handing it back through node_sync_next_take() so doses.c applies it
 * locally (the main unit's new state would do the same on the device).
 * Main (rect): one simulated node, synced while the link is up ("0 of 1" when it's down). */
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

#include <esp_log.h>
#include <esp_timer.h>
#include <sdkconfig.h>

#include "node_sync.h"
#include "sim_ctl.h"

static const char *TAG = "node_sync_sim";

#define TAKE_DELAY_US 1500000

static atomic_bool s_connected = true;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static bool s_take_pending;
static uint8_t s_take_uid;
static bool s_take_on;
static int64_t s_take_at;

void node_sync_start(void)
{
    ESP_LOGI(TAG, "link %s (key N)", atomic_load(&s_connected) ? "up" : "down");
}

void node_sync_publish(const doses_snapshot_t *snap)
{
    (void)snap;
}

bool node_sync_take_state(doses_snapshot_t *snap)
{
    (void)snap;
    return false;
}

void node_sync_status(int *synced, int *known)
{
    *known = 1;
    *synced = atomic_load(&s_connected) ? 1 : 0;
}

void node_sync_request_take(uint8_t uid, bool take)
{
    if (!atomic_load(&s_connected)) {
        ESP_LOGW(TAG, "TAKE uid %u: main unit not connected, dropped", uid);
        return;
    }
    pthread_mutex_lock(&s_lock);
    s_take_pending = true;
    s_take_uid = uid;
    s_take_on = take;
    s_take_at = esp_timer_get_time() + TAKE_DELAY_US;
    pthread_mutex_unlock(&s_lock);
    ESP_LOGI(TAG, "%s uid %u sent to the (simulated) main unit", take ? "TAKE" : "UNDO", uid);
}

bool node_sync_next_take(uint8_t *uid, bool *take)
{
    pthread_mutex_lock(&s_lock);
    bool due = s_take_pending && esp_timer_get_time() >= s_take_at;
    if (due) {
        s_take_pending = false;
        *uid = s_take_uid;
        *take = s_take_on;
    }
    pthread_mutex_unlock(&s_lock);
    if (due) {
        ESP_LOGI(TAG, "main unit applied %s uid %u", *take ? "TAKE" : "UNDO", *uid);
    }
    return due;
}

bool node_sync_connected(void)
{
    return atomic_load(&s_connected);
}

bool sim_node_toggle(void)
{
    bool now = !atomic_load(&s_connected);
    atomic_store(&s_connected, now);
    ESP_LOGI(TAG, "link %s", now ? "up" : "down");
    return now;
}
