/* Simulator Matter bridge: prints what Home would see change, and queues take/undo requests "from
 * Home" (keys H/U). As on the device, a node has no dose accessories: it ignores both. */
#include <pthread.h>
#include <string.h>

#include <esp_log.h>
#include <sdkconfig.h>

#include "matter_dev.h"
#include "sim_ctl.h"

static const char *TAG = "matter_dev_sim";

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
#if !CONFIG_MEDREMINDER_ROLE_NODE
static matter_dose_t s_pub[DOSE_MAX];
static int s_pub_count = -1; /* nothing published yet */
static bool s_pub_overdue;
#endif

#define REQ_MAX 8
static struct {
    uint8_t uid;
    bool on;
} s_req[REQ_MAX];
static int s_req_count;

void matter_dev_publish(const matter_dose_t *doses, int count, bool overdue)
{
#if CONFIG_MEDREMINDER_ROLE_NODE
    (void)doses, (void)count, (void)overdue;
#else
    if (count > DOSE_MAX) {
        count = DOSE_MAX;
    }
    pthread_mutex_lock(&s_lock);
    if (count != s_pub_count) {
        ESP_LOGI(TAG, "Home: %d dose accessories", count);
    }
    for (int i = 0; i < count; i++) {
        const matter_dose_t *d = &doses[i];
        const matter_dose_t *old = NULL;
        for (int j = 0; j < s_pub_count; j++) {
            if (s_pub[j].uid == d->uid) {
                old = &s_pub[j];
            }
        }
        if (!old) {
            ESP_LOGI(TAG, "Home: + uid %u \"%s\" (%s) %s", d->uid, d->label, d->serial, d->on ? "on" : "off");
        } else if (strcmp(old->label, d->label) != 0 || strcmp(old->serial, d->serial) != 0) {
            ESP_LOGI(TAG, "Home: uid %u renamed \"%s\" (%s)", d->uid, d->label, d->serial);
        }
        if (old && old->on != d->on) {
            ESP_LOGI(TAG, "Home: uid %u \"%s\" %s", d->uid, d->label, d->on ? "on (taken)" : "off");
        }
    }
    for (int j = 0; j < s_pub_count; j++) {
        bool kept = false;
        for (int i = 0; i < count; i++) {
            kept |= doses[i].uid == s_pub[j].uid;
        }
        if (!kept) {
            ESP_LOGI(TAG, "Home: - uid %u \"%s\"", s_pub[j].uid, s_pub[j].label);
        }
    }
    if (s_pub_count < 0 || overdue != s_pub_overdue) {
        ESP_LOGI(TAG, "Home: \"Dose overdue\" sensor %s", overdue ? "OPEN (overdue)" : "closed");
    }
    memcpy(s_pub, doses, count * sizeof(matter_dose_t));
    s_pub_count = count;
    s_pub_overdue = overdue;
    pthread_mutex_unlock(&s_lock);
#endif
}

bool matter_dev_next_request(uint8_t *uid, bool *on)
{
    pthread_mutex_lock(&s_lock);
    bool got = s_req_count > 0;
    if (got) {
        *uid = s_req[0].uid;
        *on = s_req[0].on;
        memmove(&s_req[0], &s_req[1], (size_t)(s_req_count - 1) * sizeof(s_req[0]));
        s_req_count--;
    }
    pthread_mutex_unlock(&s_lock);
    return got;
}

void matter_dev_identify(uint16_t endpoint_id)
{
    ESP_LOGI(TAG, "identify endpoint %u", endpoint_id);
}

bool sim_home_request(uint8_t uid, bool on)
{
#if CONFIG_MEDREMINDER_ROLE_NODE
    (void)uid, (void)on;
    ESP_LOGW(TAG, "a node has no dose accessories in Home");
    return false;
#else
    pthread_mutex_lock(&s_lock);
    bool ok = s_req_count < REQ_MAX;
    if (ok) {
        s_req[s_req_count].uid = uid;
        s_req[s_req_count].on = on;
        s_req_count++;
    }
    pthread_mutex_unlock(&s_lock);
    if (ok) {
        ESP_LOGI(TAG, "Home request: %s uid %u", on ? "take" : "undo", uid);
    }
    return ok;
#endif
}
