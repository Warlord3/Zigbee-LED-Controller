#pragma once

#include <cstdint>

#include "esp_err.h"

esp_err_t loadNvsByte(const char *key, uint8_t *value);
esp_err_t saveNvsByte(const char *key, uint8_t value);
esp_err_t loadColorOrder(uint8_t *order);
esp_err_t saveColorOrder(uint8_t order);
esp_err_t loadWhiteTemperature(uint8_t *temperature);
esp_err_t saveWhiteTemperature(uint8_t temperature);
