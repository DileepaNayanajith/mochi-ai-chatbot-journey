#pragma once
#include <cstdint>
enum { ESP_MAC_WIFI_SOFTAP };
inline int esp_read_mac(uint8_t* m, int) { m[4] = 0xAB; m[5] = 0x0C; return 0; }
inline uint32_t esp_random() { return 42; }
