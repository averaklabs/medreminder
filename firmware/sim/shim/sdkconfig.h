/* Simulator sdkconfig.h: the CONFIG_* that main/ reads, per layout (-DSIM_LAYOUT_ROUND / _RECT),
 * matching boards/c6_round and boards/c5_waveshare. See firmware/SIM.md. */
#pragma once

#if defined(SIM_LAYOUT_ROUND)
#define CONFIG_MEDREMINDER_ROLE_NODE 1
#define CONFIG_MEDREMINDER_UI_LAYOUT_ROUND 1
#define CONFIG_IDF_TARGET "esp32c6"
#define CONFIG_IDF_TARGET_ESP32C6 1
#elif defined(SIM_LAYOUT_RECT)
#define CONFIG_MEDREMINDER_ROLE_MAIN 1
#define CONFIG_MEDREMINDER_UI_LAYOUT_RECT 1
#define CONFIG_IDF_TARGET "esp32c5"
#define CONFIG_IDF_TARGET_ESP32C5 1
#define CONFIG_SPIRAM 1
#else
#error "Define SIM_LAYOUT_ROUND or SIM_LAYOUT_RECT"
#endif

/* -DSIM_DOSE_TEST=ON at configure time */
#if defined(SIM_DOSE_TEST)
#define CONFIG_MEDREMINDER_DOSE_TEST 1
#endif

/* Kconfig defaults (main/Kconfig.projbuild) */
#define CONFIG_MEDREMINDER_TZ "CST6CDT,M3.2.0,M11.1.0"
#define CONFIG_MEDREMINDER_NTP_SERVER "pool.ntp.org"
#define CONFIG_MEDREMINDER_UART_LINK_GPIO -1
