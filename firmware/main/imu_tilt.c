/* Tilt the node and set it back to take the next dose, from the QMI8658 accelerometer (replaced a
 * shake on 2026-11-23: hard to do consistently; before that a double tap). Detected here, not by
 * the chip's motion engine (its tap engine never reported anything on this board).
 *
 * Every sample (500 Hz) is examined: the chip queues them in its FIFO and they are read in batches
 * every POLL_MS. A short average of the samples (FILTER_SHIFT, ~60 ms) gives which way is down; the
 * rest is motion. The gesture, measured as the angle from "home" (where the node rests):
 *   - home: learned once the node has been still HOME_LEARN_MS (re-learned in place, so a new spot
 *     or stand is picked up by itself)
 *   - leave home (> HOME_DEG), get past TILT_DEG and stay there TILT_HOLD_MS: tilted
 *   - back within HOME_DEG of home and still for SETTLE_MS: done
 *   - all within GESTURE_MS of leaving home
 * Falling (under FALL_MG for FALL_MS: knocked off the shelf) or running out of time cancels it;
 * then nothing counts until the node is back home and still (or rests long enough to learn a new
 * home). Bumps don't tilt it far for long; carrying it elsewhere ends at another angle or too late.
 * The UI only takes a dose when one is due (ui_round.c), which covers moving it at other times.
 *
 * Register sequences (CTRL9 commands, FIFO read) after SensorLib's SensorQMI8658 (lewisxhe/SensorLib,
 * MIT); no code copied. */
#include "imu_tilt.h"

#include <sdkconfig.h>

#if __has_include("bsp/esp-bsp.h")
#include "bsp/esp-bsp.h"
#endif

#if CONFIG_MEDREMINDER_ROLE_NODE && BSP_CAPS_IMU

#include <math.h>

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>

#include "mem_caps.h"

static const char *TAG = "imu_tilt";

#define TILT_DEG 50
#define TILT_HOLD_MS 300
#define HOME_DEG 15
#define SETTLE_MS 1000      /* still this long back home: done */
#define GESTURE_MS 10000    /* leaving home to done */
#define STILL_MG 50         /* motion under this is still */
#define HOME_LEARN_MS 30000 /* still this long: here is home */
#define FIRST_HOME_MS 3000  /* ... at boot */
#define FALL_MG 350         /* falling: the accelerometer reads near 0 g */
#define FALL_MS 60
#define MAG_MIN 0.75f       /* the angle only counts while the reading is about 1 g (not mid-swing) */
#define MAG_MAX 1.25f
#define FILTER_SHIFT 5      /* filter += (sample - filter) / 32 per sample: ~60 ms at 500 Hz */

#define POLL_MS 40
#define SAMPLE_MS 2 /* 500 Hz */
#define FIFO_MAX 64 /* samples, stream mode: the oldest are dropped if a read comes late */

#define LSB_PER_G 4096 /* +-8 g */
#define ADDR 0x6B
#define WHOAMI 0x00
#define CTRL1 0x02
#define CTRL2 0x03
#define CTRL7 0x08
#define CTRL8 0x09
#define CTRL9 0x0A
#define FIFO_CTRL 0x14
#define FIFO_COUNT 0x15 /* + FIFO_STATUS 0x16 bits 1:0 */
#define FIFO_DATA 0x17
#define STATUS_INT 0x2D
#define CMD_ACK 0x00
#define CMD_RST_FIFO 0x04
#define CMD_REQ_FIFO 0x05
#define FIFO_STREAM_64 ((2 << 2) | 2)
#define RST_RESULT 0x4D
#define RESET 0x60

static i2c_master_dev_handle_t s_dev;
static volatile bool s_tilted, s_done;

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    uint8_t b[2] = {reg, val};
    return i2c_master_transmit(s_dev, b, sizeof(b), 50);
}

static esp_err_t rd(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, 50);
}

/* CTRL9 protocol: command, wait for CmdDone (STATUS_INT bit 7), acknowledge, wait for it to clear.
 * Done within microseconds: busy-wait (a tick is 10 ms). */
static bool command(uint8_t cmd)
{
    if (wr(CTRL9, cmd) != ESP_OK) {
        return false;
    }
    for (int step = 0; step < 2; step++) {
        int64_t until = esp_timer_get_time() + 20000;
        uint8_t st = 0;
        while (rd(STATUS_INT, &st, 1) == ESP_OK && !(st & 0x80) == !step) {
            if (esp_timer_get_time() > until) {
                ESP_LOGE(TAG, "command 0x%02x: no %s", cmd, step ? "ack" : "done");
                return false;
            }
        }
        if (step == 0 && wr(CTRL9, CMD_ACK) != ESP_OK) {
            return false;
        }
    }
    return true;
}

static bool setup(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = ADDR, .scl_speed_hz = 400000};
    if (!bus || i2c_master_bus_add_device(bus, &cfg, &s_dev) != ESP_OK) {
        return false;
    }
    wr(RESET, 0xB0);
    vTaskDelay(pdMS_TO_TICKS(20)); /* NACKs while resetting; up to 15 ms */
    uint8_t v = 0;
    for (int i = 0; i < 20 && (rd(RST_RESULT, &v, 1) != ESP_OK || v != 0x80); i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (rd(WHOAMI, &v, 1) != ESP_OK || v != 0x05) {
        ESP_LOGE(TAG, "no QMI8658 (id 0x%02x)", v);
        return false;
    }
    bool ok = wr(CTRL1, 0x40) == ESP_OK      /* address auto-increment, little endian */
              && wr(CTRL8, 0x80) == ESP_OK   /* CTRL9 handshake on STATUS_INT bit 7 */
              && wr(CTRL2, 0x24) == ESP_OK   /* +-8 g, 500 Hz */
              && command(CMD_RST_FIFO) && wr(FIFO_CTRL, FIFO_STREAM_64) == ESP_OK &&
              wr(CTRL7, 0x01) == ESP_OK;     /* accelerometer only */
    if (!ok) {
        ESP_LOGE(TAG, "setup failed");
    }
    return ok;
}

typedef enum { ST_NO_HOME, ST_HOME, ST_LEAVING, ST_TILTED, ST_AWAY } state_t;
static const char *const STATE_NAMES[] = {"no home", "home", "leaving", "tilted", "away"};

static float deg_of(float cosine)
{
    return acosf(cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine) * 180.0f / (float)M_PI;
}

/* One sample at time t (ms); NULL: invalid (the chip's -32768 marker), skipped */
static void sample(const int32_t s[3], int64_t t)
{
    static const int64_t still_lsb = (int64_t)STILL_MG * LSB_PER_G / 1000;
    static const int64_t fall_lsb = (int64_t)FALL_MG * LSB_PER_G / 1000;
    static int32_t filt[3]; /* << FILTER_SHIFT */
    static float home[3];   /* unit vector */
    static bool have_filt;
    static state_t st = ST_NO_HOME;
    static int64_t still_since, fall_since, left_at, tilt_since;
    static float peak; /* lowest cosine (largest angle) since leaving home */
    static float cos_tilt, cos_home;
    if (!s) {
        return;
    }
    if (!have_filt) {
        for (int i = 0; i < 3; i++) {
            filt[i] = s[i] << FILTER_SHIFT;
        }
        have_filt = true;
        still_since = t;
        cos_tilt = cosf(TILT_DEG * (float)M_PI / 180.0f);
        cos_home = cosf(HOME_DEG * (float)M_PI / 180.0f);
    }
    int64_t motion2 = 0, raw2 = 0;
    float v[3], mag = 0;
    for (int i = 0; i < 3; i++) {
        filt[i] += s[i] - (filt[i] >> FILTER_SHIFT);
        int32_t f = filt[i] >> FILTER_SHIFT;
        int32_t d = s[i] - f;
        motion2 += (int64_t)d * d;
        raw2 += (int64_t)s[i] * s[i];
        v[i] = (float)f;
        mag += v[i] * v[i];
    }
    mag = sqrtf(mag);
    if (motion2 > still_lsb * still_lsb) {
        still_since = t;
    }
    const int64_t still_ms = t - still_since;
    const state_t was = st;

    /* Falling cancels everything */
    if (raw2 >= fall_lsb * fall_lsb) {
        fall_since = 0;
    } else if (!fall_since) {
        fall_since = t;
    } else if (t - fall_since >= FALL_MS && (st == ST_LEAVING || st == ST_TILTED || st == ST_HOME)) {
        ESP_LOGI(TAG, "falling: cancelled");
        st = ST_AWAY;
    }

    /* Home: learned while resting (kept fresh at home; a new spot after resting there a while) */
    const bool resting = st == ST_NO_HOME || st == ST_HOME || st == ST_AWAY;
    if (resting && mag > 0 && still_ms >= (st == ST_NO_HOME ? FIRST_HOME_MS : HOME_LEARN_MS)) {
        if (st != ST_HOME) {
            float c = (v[0] * home[0] + v[1] * home[1] + v[2] * home[2]) / mag;
            if (st == ST_NO_HOME) {
                ESP_LOGI(TAG, "home learned");
            } else {
                ESP_LOGI(TAG, "new home, %.0f deg from the last", deg_of(c));
            }
            st = ST_HOME;
        }
        for (int i = 0; i < 3; i++) {
            home[i] = v[i] / mag;
        }
    }

    if ((st == ST_LEAVING || st == ST_TILTED) && t - left_at > GESTURE_MS) {
        ESP_LOGI(TAG, "too slow: cancelled (got to %.0f deg)", deg_of(peak));
        st = ST_AWAY;
    }

    /* The angle from home, while the reading is about 1 g (mid-swing it isn't just gravity) */
    float g = mag / LSB_PER_G;
    if (st != ST_NO_HOME && g >= MAG_MIN && g <= MAG_MAX) {
        float c = (v[0] * home[0] + v[1] * home[1] + v[2] * home[2]) / mag;
        if (c < peak) {
            peak = c;
        }
        switch (st) {
        case ST_HOME:
            if (c < cos_home) {
                st = ST_LEAVING;
                left_at = t;
                tilt_since = 0;
                peak = c;
            }
            break;
        case ST_LEAVING:
            if (c >= cos_home) {
                if (peak < cosf(30 * (float)M_PI / 180.0f)) {
                    ESP_LOGI(TAG, "back home, only got to %.0f deg", deg_of(peak));
                }
                st = ST_HOME;
            } else if (c >= cos_tilt) {
                tilt_since = 0;
            } else if (!tilt_since) {
                tilt_since = t;
            } else if (t - tilt_since >= TILT_HOLD_MS) {
                ESP_LOGI(TAG, "tilted %.0f deg", deg_of(c));
                st = ST_TILTED;
            }
            break;
        case ST_TILTED:
            if (c >= cos_home && still_ms >= SETTLE_MS) {
                ESP_LOGI(TAG, "set down %.0f deg from home (got to %.0f, %d ms): take", deg_of(c), deg_of(peak),
                         (int)(t - left_at));
                st = ST_HOME;
                s_done = true;
            }
            break;
        case ST_AWAY:
            if (c >= cos_home && still_ms >= SETTLE_MS) {
                ESP_LOGI(TAG, "back home");
                st = ST_HOME;
            }
            break;
        default:
            break;
        }
    }
    if (st != was) {
        ESP_LOGD(TAG, "%s -> %s", STATE_NAMES[was], STATE_NAMES[st]);
    }
    s_tilted = st == ST_TILTED;
}

/* FIFO: count (in 2-byte words), request read mode, read, back to filling */
static int read_fifo(uint8_t *buf, int max_bytes)
{
    uint8_t c[2];
    if (rd(FIFO_COUNT, c, 2) != ESP_OK) {
        return 0;
    }
    int bytes = 2 * (((c[1] & 0x03) << 8) | c[0]);
    bytes -= bytes % 6;
    bytes = bytes > max_bytes ? max_bytes : bytes;
    if (bytes == 0 || !command(CMD_REQ_FIFO)) {
        return 0;
    }
    esp_err_t err = rd(FIFO_DATA, buf, bytes);
    wr(FIFO_CTRL, FIFO_STREAM_64); /* clears read mode */
    return err == ESP_OK ? bytes : 0;
}

static void task(void *arg)
{
    (void)arg;
    if (!setup()) {
        vTaskDeleteWithCaps(NULL);
        return;
    }
    ESP_LOGI(TAG, "tilt past %d deg (%d ms), back within %d deg and still %d ms, all within %d ms", TILT_DEG,
             TILT_HOLD_MS, HOME_DEG, SETTLE_MS, GESTURE_MS);
    static uint8_t buf[FIFO_MAX * 6];
    /* The first read after power-up holds junk (-32768s, a half-written sample): skip a while */
    int64_t start = esp_timer_get_time() / 1000 + 300;
    int reads = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        int n = read_fifo(buf, sizeof(buf)) / 6;
        if (++reads == 25) {
            ESP_LOGI(TAG, "%d samples per read (expect ~%d)", n, POLL_MS / SAMPLE_MS);
        }
        int64_t now = esp_timer_get_time() / 1000;
        if (now < start) {
            continue;
        }
        for (int k = 0; k < n; k++) {
            const uint8_t *a = buf + k * 6;
            int32_t s[3] = {(int16_t)(a[0] | a[1] << 8), (int16_t)(a[2] | a[3] << 8), (int16_t)(a[4] | a[5] << 8)};
            sample(s[0] == INT16_MIN && s[1] == INT16_MIN && s[2] == INT16_MIN ? NULL : s,
                   now - (int64_t)(n - 1 - k) * SAMPLE_MS);
        }
    }
}

void imu_tilt_start(void)
{
    if (xTaskCreatePinnedToCoreWithCaps(task, "imu_tilt", 3072, NULL, 2, NULL, tskNO_AFFINITY, MEM_CAPS_BULK) !=
        pdPASS) {
        ESP_LOGE(TAG, "task create failed");
    }
}

bool imu_tilt_tilted(void)
{
    return s_tilted;
}

bool imu_tilt_take(void)
{
    bool d = s_done;
    s_done = false;
    return d;
}

#else

void imu_tilt_start(void) {}

bool imu_tilt_tilted(void)
{
    return false;
}

bool imu_tilt_take(void)
{
    return false;
}

#endif
