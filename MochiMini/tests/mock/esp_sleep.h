#pragma once
#include <cstdint>
typedef int esp_err_t;
enum { ESP_OK, ESP_GPIO_WAKEUP_GPIO_HIGH };
inline uint64_t wakeMask = 0;
inline int sleeps = 0;
inline int esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(uint64_t m, int) { wakeMask = m; return ESP_OK; }
inline const char* esp_err_to_name(int) { return ""; }
inline void esp_deep_sleep_start() { ++sleeps; }
