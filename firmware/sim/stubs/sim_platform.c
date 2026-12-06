/* Simulator: ESP-IDF basics on the host (log, timer, chip facts, CRC, tasks, semaphores) */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <esp_app_desc.h>
#include <esp_chip_info.h>
#include <esp_err.h>
#include <esp_flash.h>
#include <esp_log.h>
#include <esp_psram.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <sdkconfig.h>

/* ---- time since start (monotonic, never moved by the simulated wall clock) ---- */

static int64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static int64_t s_start_us;
__attribute__((constructor)) static void start_clock(void)
{
    s_start_us = now_us();
}

int64_t esp_timer_get_time(void)
{
    return now_us() - s_start_us;
}

uint32_t esp_log_timestamp(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

TickType_t xTaskGetTickCount(void)
{
    return (TickType_t)(esp_timer_get_time() / 1000);
}

/* ---- log: "I (1234) tag: msg", like the serial console ---- */

static pthread_mutex_t s_log_lock = PTHREAD_MUTEX_INITIALIZER;

void sim_log(char level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&s_log_lock);
    printf("%c (%u) %s: ", level, (unsigned)esp_log_timestamp(), tag);
    vprintf(fmt, ap);
    putchar('\n');
    fflush(stdout);
    pthread_mutex_unlock(&s_log_lock);
    va_end(ap);
}

const char *esp_err_to_name(esp_err_t code)
{
    switch (code) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_NO_MEM: return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_INVALID_SIZE: return "ESP_ERR_INVALID_SIZE";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_NOT_SUPPORTED: return "ESP_ERR_NOT_SUPPORTED";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    case ESP_ERR_NVS_NOT_FOUND: return "ESP_ERR_NVS_NOT_FOUND";
    case ESP_ERR_NVS_INVALID_LENGTH: return "ESP_ERR_NVS_INVALID_LENGTH";
    default: return "ESP_ERR_?";
    }
}

void sim_error_check_failed(esp_err_t rc, const char *file, int line, const char *expr)
{
    fprintf(stderr, "ESP_ERROR_CHECK failed: %s (0x%x) at %s:%d: %s\n", esp_err_to_name(rc), rc, file, line, expr);
    abort();
}

/* ---- chip facts for the About screen: the simulated board's ---- */

void esp_chip_info(esp_chip_info_t *info)
{
    memset(info, 0, sizeof(*info));
    info->cores = 1;
#if CONFIG_IDF_TARGET_ESP32C5
    info->revision = 102; /* the user's C5: rev 1.2 */
#else
    info->revision = 2; /* the user's C6: rev 0.2 */
#endif
}

esp_err_t esp_flash_get_size(esp_flash_t *chip, uint32_t *out_size)
{
    (void)chip;
#if CONFIG_IDF_TARGET_ESP32C5
    *out_size = 32u << 20;
#else
    *out_size = 16u << 20;
#endif
    return ESP_OK;
}

size_t esp_psram_get_size(void)
{
#if CONFIG_SPIRAM
    return 8u << 20;
#else
    return 0;
#endif
}

const esp_app_desc_t *esp_app_get_description(void)
{
    static const esp_app_desc_t desc = {.version = SIM_PROJECT_VER, .project_name = "medreminder"};
    return &desc;
}

uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    crc = ~crc;
    while (len--) {
        crc ^= *buf++;
        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
        }
    }
    return ~crc;
}

/* ---- tasks: detached pthreads ---- */

typedef struct {
    TaskFunction_t fn;
    void *arg;
    char name[16];
} task_start_t;

static void *task_entry(void *p)
{
    task_start_t s = *(task_start_t *)p;
    free(p);
    pthread_setname_np(s.name);
    s.fn(s.arg);
    return NULL;
}

BaseType_t xTaskCreatePinnedToCoreWithCaps(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                                           UBaseType_t prio, TaskHandle_t *out, BaseType_t core, uint32_t caps)
{
    (void)prio, (void)core, (void)caps;
    task_start_t *s = malloc(sizeof(*s));
    if (!s) {
        return pdFAIL;
    }
    s->fn = fn;
    s->arg = arg;
    snprintf(s->name, sizeof(s->name), "%s", name ? name : "task");
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    /* Host code (printf, SDL, libc) needs more than the firmware's stacks: at least 256KB */
    pthread_attr_setstacksize(&attr, stack < (256u << 10) ? (256u << 10) : stack);
    pthread_t th;
    int rc = pthread_create(&th, &attr, task_entry, s);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        free(s);
        return pdFAIL;
    }
    if (out) {
        *out = (TaskHandle_t)th;
    }
    return pdPASS;
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                                   UBaseType_t prio, TaskHandle_t *out, BaseType_t core)
{
    return xTaskCreatePinnedToCoreWithCaps(fn, name, stack, arg, prio, out, core, 0);
}

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                       TaskHandle_t *out)
{
    return xTaskCreatePinnedToCoreWithCaps(fn, name, stack, arg, prio, out, tskNO_AFFINITY, 0);
}

void vTaskDelete(TaskHandle_t task)
{
    if (task == NULL || (pthread_t)task == pthread_self()) {
        pthread_exit(NULL);
    }
    /* Deleting another task: main/ never does this */
    fprintf(stderr, "vTaskDelete of another task is not supported in the simulator\n");
    abort();
}

void vTaskDeleteWithCaps(TaskHandle_t task)
{
    vTaskDelete(task);
}

void vTaskDelay(TickType_t ticks)
{
    usleep((useconds_t)ticks * 1000);
}

/* ---- semaphores: recursive pthread mutexes ---- */

struct sim_sem {
    pthread_mutex_t m;
};

SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void)
{
    SemaphoreHandle_t s = malloc(sizeof(*s));
    if (!s) {
        return NULL;
    }
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&s->m, &attr);
    pthread_mutexattr_destroy(&attr);
    return s;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    return xSemaphoreCreateRecursiveMutex();
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks)
{
    if (ticks == portMAX_DELAY) {
        return pthread_mutex_lock(&s->m) == 0 ? pdTRUE : pdFALSE;
    }
    for (TickType_t waited = 0;; waited++) {
        if (pthread_mutex_trylock(&s->m) == 0) {
            return pdTRUE;
        }
        if (waited >= ticks) {
            return pdFALSE;
        }
        usleep(1000);
    }
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    return pthread_mutex_unlock(&s->m) == 0 ? pdTRUE : pdFALSE;
}

void vSemaphoreDelete(SemaphoreHandle_t s)
{
    pthread_mutex_destroy(&s->m);
    free(s);
}
