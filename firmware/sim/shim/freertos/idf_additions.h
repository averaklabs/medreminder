/* Simulator: IDF's caps variants (stack placement is meaningless on the host) */
#pragma once
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

BaseType_t xTaskCreatePinnedToCoreWithCaps(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                                           UBaseType_t prio, TaskHandle_t *out, BaseType_t core,
                                           uint32_t caps);
void vTaskDeleteWithCaps(TaskHandle_t task);

#ifdef __cplusplus
}
#endif
