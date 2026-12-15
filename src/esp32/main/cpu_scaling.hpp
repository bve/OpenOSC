#pragma once
#include "sdkconfig.h"

// ESP-IDF enables dynamic frequency scaling only after esp_pm_configure, unless
// CONFIG_PM_DFS_INIT_AUTO did it at startup. The C5 build uses that automatic
// setup. The C3 and S3 builds must not: their UART1 clock is APB, and APB stays
// 80 MHz at 80 and 160 MHz but falls to the crystal (40 MHz) below that, which
// would change the instrument link baud. Light sleep stays off on every target.
#if CONFIG_PM_ENABLE && !CONFIG_PM_DFS_INIT_AUTO
#include "esp_err.h"
#include "esp_pm.h"
#endif

namespace openosc::companion {
inline void configureCpuScaling() {
#if CONFIG_PM_ENABLE && !CONFIG_PM_DFS_INIT_AUTO
    esp_pm_config_t config{};
    config.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    config.min_freq_mhz = 80;
    config.light_sleep_enable = false;
    ESP_ERROR_CHECK(esp_pm_configure(&config));
#endif
}
}
