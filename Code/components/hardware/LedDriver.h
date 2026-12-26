#pragma once

#include "esp_err.h"
#include "ColorOrder.h"
#include "rgbw_led.hpp"
#include "rgbw_pwm_encoder.hpp"

class LedDriver
{
public:
    LedDriver();
    esp_err_t initialize();
    esp_err_t setColor(const RgbwColor &color, ColorOrder order);

private:
    RgbwPwmEncoder encoder_;
    RgbwLed led_;
};
