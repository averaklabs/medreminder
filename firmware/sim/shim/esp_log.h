/* Simulator: ESP_LOGx print "I (ms) tag: msg" to stdout, like the serial log */
#pragma once
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"
#include "sdkconfig.h" /* IDF headers pull it in; main/ relies on that (ui_about.c) */

#ifdef __cplusplus
extern "C" {
#endif

uint32_t esp_log_timestamp(void); /* ms since start */
void sim_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#define ESP_LOGE(tag, fmt, ...) sim_log('E', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) sim_log('W', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) sim_log('I', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) do { (void)(tag); } while (0)
#define ESP_LOGV(tag, fmt, ...) do { (void)(tag); } while (0)

#ifdef __cplusplus
}
#endif
