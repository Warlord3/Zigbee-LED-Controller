#pragma once

#include "esp_err.h"
#include "rgbw_led.hpp"

esp_err_t zigbee_app_start(RgbwLed &led);
