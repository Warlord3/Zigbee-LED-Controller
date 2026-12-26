#pragma once

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "rgbw_led.hpp"

struct RgbwPwmConfig {
    gpio_num_t pins[4];
    ledc_mode_t speed_mode;
    ledc_timer_t timer;
    ledc_channel_t channels[4];
    ledc_timer_bit_t resolution;
    uint32_t frequency_hz;
    uint32_t max_duty;
};

class RgbwPwmEncoder final : public RgbwEncoder {
public:
    explicit RgbwPwmEncoder(const RgbwPwmConfig &config);

    esp_err_t initialize();
    esp_err_t encode(const RgbwColor &color) override;

private:
    RgbwPwmConfig config_;
    bool initialized_{false};
};
