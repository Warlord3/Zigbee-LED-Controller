#include "LedDriver.h"

namespace
{
RgbwPwmConfig makeConfig()
{
    RgbwPwmConfig config{};
    config.pins[0] = GPIO_NUM_19;
    config.pins[1] = GPIO_NUM_18;
    config.pins[2] = GPIO_NUM_3;
    config.pins[3] = GPIO_NUM_2;
    config.speed_mode = LEDC_LOW_SPEED_MODE;
    config.timer = LEDC_TIMER_0;
    config.channels[0] = LEDC_CHANNEL_0;
    config.channels[1] = LEDC_CHANNEL_1;
    config.channels[2] = LEDC_CHANNEL_2;
    config.channels[3] = LEDC_CHANNEL_3;
    config.resolution = LEDC_TIMER_13_BIT;
    config.frequency_hz = 5000;
    config.max_duty = (1U << 13) - 1;
    return config;
}
}

LedDriver::LedDriver() : encoder_(makeConfig()), led_(encoder_) {}

esp_err_t LedDriver::initialize()
{
    const esp_err_t err = encoder_.initialize();
    return err == ESP_OK ? led_.setColor({0, 0, 0, 0}) : err;
}

esp_err_t LedDriver::setColor(const RgbwColor &color, ColorOrder order)
{
    return led_.setColor(colorForOutput(color, order));
}
