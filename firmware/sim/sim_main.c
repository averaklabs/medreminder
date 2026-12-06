/* MedReminder desktop simulator: SDL window, input, main loop. See firmware/SIM.md.
 * Starts the firmware's UI (main/ui.c) the way app_main does, with sim/stubs/ standing in for
 * Matter, Thread, audio and the IMU. LVGL runs on this (main) thread: SDL on macOS needs that. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "lvgl.h"
#include LV_SDL_INCLUDE_PATH

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include "doses.h"
#include "node_sync.h"
#include "sim_ctl.h"
#include "sim_time.h"
#include "time_sync.h"
#include "ui.h"

#undef time /* sim_time.h: this file names the simulated clock explicitly */

#if defined(SIM_LAYOUT_ROUND)
#define SIM_W 240
#define SIM_H 240
#define SIM_LAYOUT "round"
#define SIM_NAME "sim_round (c6_round node)"
#elif defined(SIM_LAYOUT_RECT)
#define SIM_W 320
#define SIM_H 240
#define SIM_LAYOUT "rect"
#define SIM_NAME "sim_rect (c5_waveshare main unit)"
#else
#error "Define SIM_LAYOUT_ROUND or SIM_LAYOUT_RECT"
#endif

static const char *TAG = "sim";

#define MAX_SHOTS 16

static lv_display_t *s_disp;
static const char *s_shot_dir = "build/sim/shots";

static void usage(const char *argv0)
{
    printf("usage: %s [options]\n"
           "  --zoom N            window scale (default 2)\n"
           "  --at \"YYYY-MM-DD HH:MM\"  start the clock there (device time zone; default: now)\n"
           "  --reset             wipe the saved settings (~/.medreminder-sim/%s) first\n"
           "  --shot MS           save a PNG of the screen MS ms after start (repeatable)\n"
           "  --shot-dir DIR      where --shot writes (default build/sim/shots)\n"
           "  --exit-after MS     quit MS ms after start\n"
           "  --key MS:KEY        press KEY MS ms after start (repeatable; KEY as in the table,\n"
           "                      shift+T for Shift+T), e.g. --key 3000:T --key 4000:S\n"
           "  --click MS:X,Y[:HOLD]  touch screen pixel X,Y MS ms after start for HOLD ms (default\n"
           "                      150; taps under 100 ms don't count on the device) (rect)\n",
           argv0, SIM_LAYOUT);
}

/* "YYYY-MM-DD HH:MM" in the device's time zone (TZ already set) */
static bool parse_at(const char *s, time_t *out)
{
    struct tm tm = {0};
    if (sscanf(s, "%d-%d-%d %d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min) != 5) {
        return false;
    }
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    tm.tm_isdst = -1;
    *out = mktime(&tm);
    return *out != (time_t)-1;
}

/* ---- screenshots: the display's frame buffer (RGB565, every layer drawn) as a PNG ---- */

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len)
{
    uint8_t be[4] = {len >> 24, len >> 16, len >> 8, len};
    fwrite(be, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (len) {
        fwrite(data, 1, len, f);
    }
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (len) {
        crc = crc32(crc, data, len);
    }
    uint8_t c[4] = {crc >> 24, crc >> 16, crc >> 8, crc};
    fwrite(c, 1, 4, f);
}

static bool write_png(const char *path, const uint8_t *rgb, int w, int h)
{
    size_t raw_len = (size_t)h * (1 + w * 3);
    uint8_t *raw = malloc(raw_len);
    uLongf z_len = compressBound(raw_len);
    uint8_t *z = malloc(z_len);
    bool ok = raw && z;
    if (ok) {
        for (int y = 0; y < h; y++) {
            raw[y * (1 + w * 3)] = 0; /* filter: none */
            memcpy(&raw[y * (1 + w * 3) + 1], &rgb[y * w * 3], w * 3);
        }
        ok = compress2(z, &z_len, raw, raw_len, 9) == Z_OK;
    }
    FILE *f = ok ? fopen(path, "wb") : NULL;
    if (f) {
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
        uint8_t ihdr[13] = {w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0};
        fwrite(sig, 1, 8, f);
        png_chunk(f, "IHDR", ihdr, 13);
        png_chunk(f, "IDAT", z, (uint32_t)z_len);
        png_chunk(f, "IEND", NULL, 0);
        ok = fclose(f) == 0;
    } else {
        ok = false;
    }
    free(raw);
    free(z);
    return ok;
}

static void mkdirs(const char *path)
{
    char p[512];
    snprintf(p, sizeof(p), "%s", path);
    for (char *s = p + 1; *s; s++) {
        if (*s == '/') {
            *s = '\0';
            mkdir(p, 0755);
            *s = '/';
        }
    }
    mkdir(p, 0755);
}

static void take_shot(void)
{
    lv_lock();
    lv_draw_buf_t *buf = lv_display_get_buf_active(s_disp);
    if (!buf || buf->header.cf != LV_COLOR_FORMAT_RGB565) {
        lv_unlock();
        ESP_LOGE(TAG, "screenshot: no RGB565 frame buffer");
        return;
    }
    int w = buf->header.w, h = buf->header.h;
    uint8_t *rgb = malloc((size_t)w * h * 3);
    for (int y = 0; rgb && y < h; y++) {
        const uint16_t *row = (const uint16_t *)(buf->data + (size_t)y * buf->header.stride);
        for (int x = 0; x < w; x++) {
            uint16_t c = row[x];
            uint8_t *o = &rgb[((size_t)y * w + x) * 3];
            o[0] = (uint8_t)(((c >> 11) & 0x1f) * 255 / 31);
            o[1] = (uint8_t)(((c >> 5) & 0x3f) * 255 / 63);
            o[2] = (uint8_t)((c & 0x1f) * 255 / 31);
        }
    }
    lv_unlock();
    if (!rgb) {
        return;
    }
    mkdirs(s_shot_dir);
    time_t now = sim_time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char path[600];
    snprintf(path, sizeof(path), "%s/%s_%04d%02d%02d_%02d%02d%02d_%u.png", s_shot_dir, SIM_LAYOUT, tm.tm_year + 1900,
             tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (unsigned)(esp_timer_get_time() / 1000));
    if (write_png(path, rgb, w, h)) {
        ESP_LOGI(TAG, "screenshot %s", path);
    } else {
        ESP_LOGE(TAG, "screenshot %s failed", path);
    }
    free(rgb);
}

/* ---- keys (SIM.md "Keyboard"): SDL key presses and --key are queued, then run on this thread
 * between LVGL passes, holding the LVGL lock (doses_* belong to the UI task, which is LVGL's) ---- */

#define MAX_SCRIPTED 64
#define KEYQ 32

static char s_keyq[KEYQ];
static int s_keyq_head, s_keyq_count;

static void key_push(char k)
{
    if (s_keyq_count < KEYQ) {
        s_keyq[(s_keyq_head + s_keyq_count++) % KEYQ] = k;
    }
}

/* SDL event watch: runs on the main thread inside LVGL's SDL_PollEvent */
static int key_watch(void *data, SDL_Event *e)
{
    (void)data;
    if (e->type != SDL_KEYDOWN || e->key.repeat) {
        return 0;
    }
    SDL_Keycode k = e->key.keysym.sym;
    if (k >= 'a' && k <= 'z') {
        bool shift = e->key.keysym.mod & KMOD_SHIFT;
        key_push(shift ? (char)(k - 'a' + 'A') : (char)k); /* lower: key, upper: Shift+key */
    }
    return 0;
}

static void print_keys(void)
{
    printf("\n"
           "| Key     | Does |\n"
           "|---------|------|\n"
           "| S       | Shake: the node takes the next dose (round only) |\n"
           "| T       | Clock +1 min |\n"
           "| Shift+T | Clock +1 hr |\n"
           "| D       | Clock to 23:59 today (midnight rollover test) |\n"
           "| H       | Home: take the next due dose (rect: main unit has the accessories) |\n"
           "| U       | Home: undo the last taken dose (rect) |\n"
           "| N       | Toggle the node link (round: connected; rect: 1 node synced) |\n"
           "| P       | Print the dose state as a table |\n"
           "| X       | Screenshot to %s |\n"
           "| Q       | Quit |\n\n",
           s_shot_dir);
}

static const char *state_name(dose_state_t st)
{
    switch (st) {
    case DOSE_TAKEN: return "taken";
    case DOSE_NEXT: return "next";
    case DOSE_LATER: return "later";
    case DOSE_OVERDUE: return "OVERDUE";
    }
    return "?";
}

static void print_doses(void)
{
    static doses_snapshot_t snap;
    static dose_state_t states[DOSE_MAX];
    static bool due[DOSE_MAX];
    doses_get_snapshot(&snap);
    for (int i = 0; i < snap.count; i++) {
        states[i] = dose_state(i);
        due[i] = dose_due_today(i);
    }
    time_t now = sim_time(NULL);
    char clock[32];
    strftime(clock, sizeof(clock), "%a %Y-%m-%d %H:%M:%S", localtime(&now));
    printf("\nclock %s, taken bits for %u, overdue after %u min, %u doses\n", clock, (unsigned)snap.date,
           (unsigned)snap.overdue_min, (unsigned)snap.count);
    printf("|  # | time | name            | days    | color | uid | today | state   |\n"
           "|----|------|-----------------|---------|-------|-----|-------|---------|\n");
    static const char wd[] = "SMTWTFS";
    for (int i = 0; i < snap.count; i++) {
        const dose_def_t *d = &snap.defs[i];
        char t[8], days[8];
        dose_format_time(d->minute, t, sizeof(t));
        for (int w = 0; w < 7; w++) {
            days[w] = (d->days & (1u << w)) ? wd[w] : '.';
        }
        days[7] = '\0';
        printf("| %2d | %s | %-15s | %s | %5u | %3u | %-5s | %-7s |\n", i, t, d->name, days, d->color, d->uid,
               due[i] ? "due" : "no", (snap.taken & (1u << i)) ? "taken" : state_name(states[i]));
    }
    printf("\n");
}

static void set_clock_2359(void)
{
    time_t now = sim_time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    tm.tm_hour = 23;
    tm.tm_min = 59;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    sim_time_set(mktime(&tm));
}

static void log_clock(const char *why)
{
    time_t now = sim_time(NULL);
    char buf[32];
    strftime(buf, sizeof(buf), "%a %Y-%m-%d %H:%M", localtime(&now));
    ESP_LOGI(TAG, "%s: clock %s", why, buf);
}

static bool s_quit;

static void run_key(char k)
{
    lv_lock();
    switch (k) {
    case 's':
#if defined(SIM_LAYOUT_ROUND)
        sim_shake();
#else
        ESP_LOGW(TAG, "S: only the node (round) has the IMU");
#endif
        break;
    case 't':
        sim_time_add(60);
        log_clock("T +1 min");
        break;
    case 'T':
        sim_time_add(3600);
        log_clock("Shift+T +1 hr");
        break;
    case 'd':
        set_clock_2359();
        log_clock("D");
        break;
    case 'h': {
        int i = doses_next();
        if (i < 0) {
            ESP_LOGW(TAG, "H: no dose left to take today");
        } else {
            sim_home_request(dose_def(i)->uid, true);
        }
        break;
    }
    case 'u': {
        int last = -1;
        for (int i = 0; i < doses_count(); i++) {
            if (dose_due_today(i) && dose_taken(i)) {
                last = i;
            }
        }
        if (last < 0) {
            ESP_LOGW(TAG, "U: nothing taken today");
        } else {
            sim_home_request(dose_def(last)->uid, false);
        }
        break;
    }
    case 'n':
        sim_node_toggle();
        break;
    case 'p':
        print_doses();
        break;
    case 'x':
        lv_unlock();
        take_shot();
        return;
    case 'q':
        s_quit = true;
        break;
    default:
        break;
    }
    lv_unlock();
}

/* "3000:T" -> 3000 ms, 't'; "3000:shift+T" -> 'T' */
static bool parse_key_arg(const char *s, int64_t *ms, char *key)
{
    char *end;
    long long v = strtoll(s, &end, 10);
    if (end == s || *end != ':') {
        return false;
    }
    const char *k = end + 1;
    bool shift = false;
    if (!strncasecmp(k, "shift+", 6)) {
        shift = true;
        k += 6;
    }
    if (strlen(k) != 1 || !((k[0] >= 'a' && k[0] <= 'z') || (k[0] >= 'A' && k[0] <= 'Z'))) {
        return false;
    }
    char c = (char)(k[0] | 0x20);
    *ms = v;
    *key = shift ? (char)(c - 'a' + 'A') : c;
    return true;
}

/* ---- scripted touches (--click): a second pointer next to the mouse ---- */

#define MAX_CLICKS 64

static struct {
    int64_t at, hold;
    int x, y;
} s_clicks[MAX_CLICKS];
static int s_click_count;
static int s_click_next;   /* next click to start */
static int64_t s_click_end; /* while pressed: when to release; 0 = released */
static lv_point_t s_click_pt;

static void click_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point = s_click_pt;
    data->state = s_click_end ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Main loop: press/release on time */
static void clicks_poll(int64_t up_ms)
{
    if (s_click_end && up_ms >= s_click_end) {
        s_click_end = 0;
    } else if (!s_click_end && s_click_next < s_click_count && up_ms >= s_clicks[s_click_next].at) {
        s_click_pt.x = s_clicks[s_click_next].x;
        s_click_pt.y = s_clicks[s_click_next].y;
        s_click_end = up_ms + s_clicks[s_click_next].hold;
        ESP_LOGI(TAG, "touch %d,%d for %lld ms", s_click_pt.x, s_click_pt.y, (long long)s_clicks[s_click_next].hold);
        s_click_next++;
    }
}

/* "3000:160,120" or "3000:160,120:1200" */
static bool parse_click_arg(const char *s)
{
    long long at, hold = 150;
    int x, y;
    int n = sscanf(s, "%lld:%d,%d:%lld", &at, &x, &y, &hold);
    if (n < 3 || s_click_count >= MAX_CLICKS || x < 0 || y < 0 || x >= SIM_W || y >= SIM_H || hold < 1) {
        return false;
    }
    s_clicks[s_click_count].at = at;
    s_clicks[s_click_count].x = x;
    s_clicks[s_click_count].y = y;
    s_clicks[s_click_count].hold = hold;
    s_click_count++;
    return true;
}

int main(int argc, char **argv)
{
    float zoom = 2;
    bool reset = false;
    const char *at = NULL;
    int64_t shots[MAX_SHOTS];
    int shot_count = 0;
    int64_t exit_after = -1;
    int64_t key_at[MAX_SCRIPTED];
    char key_k[MAX_SCRIPTED];
    int key_count = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool has_val = i + 1 < argc;
        if (!strcmp(a, "--zoom") && has_val) {
            zoom = (float)atof(argv[++i]);
            if (zoom < 1) {
                zoom = 1;
            }
        } else if (!strcmp(a, "--at") && has_val) {
            at = argv[++i];
        } else if (!strcmp(a, "--reset")) {
            reset = true;
        } else if (!strcmp(a, "--shot") && has_val && shot_count < MAX_SHOTS) {
            shots[shot_count++] = atoll(argv[++i]);
        } else if (!strcmp(a, "--shot-dir") && has_val) {
            s_shot_dir = argv[++i];
        } else if (!strcmp(a, "--exit-after") && has_val) {
            exit_after = atoll(argv[++i]);
        } else if (!strcmp(a, "--click") && has_val) {
            if (!parse_click_arg(argv[++i])) {
                fprintf(stderr, "--click: expected MS:X,Y[:HOLD] inside %dx%d, got \"%s\"\n", SIM_W, SIM_H, argv[i]);
                return 2;
            }
        } else if (!strcmp(a, "--key") && has_val && key_count < MAX_SCRIPTED) {
            if (!parse_key_arg(argv[++i], &key_at[key_count], &key_k[key_count])) {
                fprintf(stderr, "--key: expected MS:KEY (e.g. 3000:T or 3000:shift+T), got \"%s\"\n", argv[i]);
                return 2;
            }
            key_count++;
        } else {
            usage(argv[0]);
            return strcmp(a, "--help") && strcmp(a, "-h") ? 2 : 0;
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* As app_main: NVS, (Matter), node sync, time, then the UI */
    sim_nvs_init(SIM_LAYOUT, reset);
    time_sync_start(); /* sets the device's TZ: --at is read in it */
    if (at) {
        time_t t;
        if (!parse_at(at, &t)) {
            fprintf(stderr, "--at: expected \"YYYY-MM-DD HH:MM\", got \"%s\"\n", at);
            return 2;
        }
        sim_time_set(t);
    }
    {
        time_t now = sim_time(NULL);
        char buf[40];
        strftime(buf, sizeof(buf), "%a %Y-%m-%d %H:%M:%S %Z", localtime(&now));
        ESP_LOGI(TAG, "%s: %dx%d at %gx zoom, LVGL %d.%d.%d, clock %s", SIM_NAME, SIM_W, SIM_H, zoom,
                 LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH, buf);
    }

    lv_init();
    /* The window must be made on the main thread (macOS); the BSP stub hands it to ui.c */
    s_disp = lv_sdl_window_create(SIM_W, SIM_H);
    lv_sdl_window_set_zoom(s_disp, zoom);
    lv_sdl_window_set_title(s_disp, SIM_NAME);
#if defined(SIM_LAYOUT_RECT)
    lv_sdl_mouse_create(); /* the C5's touch panel; text goes in with LVGL's on-screen keyboard,
                            * as on the device (the host keys are simulator commands) */
#endif
    if (s_click_count) {
        /* clicks must be in time order: sort them */
        for (int i = 1; i < s_click_count; i++) {
            for (int j = i; j > 0 && s_clicks[j].at < s_clicks[j - 1].at; j--) {
                typeof(s_clicks[0]) t = s_clicks[j];
                s_clicks[j] = s_clicks[j - 1];
                s_clicks[j - 1] = t;
            }
        }
        lv_indev_t *touch = lv_indev_create();
        lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(touch, click_read_cb);
        lv_indev_set_display(touch, s_disp);
    }
    SDL_AddEventWatch(key_watch, NULL);
    print_keys();
    sim_bsp_set_display(s_disp);

    node_sync_start();
    ui_start();

    /* LVGL runs here; ui.c's ui_init task builds the screens on its own thread under lv_lock */
    bool shot_done[MAX_SHOTS] = {0};
    bool key_done[MAX_SCRIPTED] = {0};
    for (;;) {
        uint32_t ms = lv_timer_handler();
        int64_t up = esp_timer_get_time() / 1000;
        clicks_poll(up);
        for (int i = 0; i < key_count; i++) {
            if (!key_done[i] && up >= key_at[i]) {
                key_done[i] = true;
                key_push(key_k[i]);
            }
        }
        while (s_keyq_count > 0) {
            char k = s_keyq[s_keyq_head];
            s_keyq_head = (s_keyq_head + 1) % KEYQ;
            s_keyq_count--;
            run_key(k);
        }
        if (s_quit) {
            ESP_LOGI(TAG, "quit");
            lv_sdl_quit();
            return 0;
        }
        for (int i = 0; i < shot_count; i++) {
            if (!shot_done[i] && up >= shots[i]) {
                shot_done[i] = true;
                take_shot();
            }
        }
        if (exit_after >= 0 && up >= exit_after) {
            ESP_LOGI(TAG, "exit after %lld ms", (long long)exit_after);
            lv_sdl_quit();
            return 0;
        }
        if (ms > 10) {
            ms = 10;
        }
        usleep(ms * 1000);
    }
}
