#include "rgbw_pwm_encoder.hpp"
#include "rgbw_pwm_math.hpp"

#include <array>

namespace {

constexpr size_t kChannelCount = 4;

bool validConfig(const RgbwPwmConfig &config)
{
    if (config.frequency_hz == 0 || config.max_duty == 0) {
        return false;
    }

    for (size_t i = 0; i < kChannelCount; ++i) {
        if (config.pins[i] < 0 || config.channels[i] < LEDC_CHANNEL_0 || config.channels[i] >= LEDC_CHANNEL_MAX) {
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (config.pins[i] == config.pins[j] || config.channels[i] == config.channels[j]) {
                return false;
            }
        }
    }

    return true;
}

} // namespace

RgbwPwmEncoder::RgbwPwmEncoder(const RgbwPwmConfig &config) : config_(config) {}

esp_err_t RgbwPwmEncoder::initialize()
{
    if (initialized_) {
        return ESP_OK;
    }
    if (!validConfig(config_)) {
        return ESP_ERR_INVALID_ARG;
    }

    ledc_timer_config_t timer_config{};
    timer_config.speed_mode = config_.speed_mode;
    timer_config.duty_resolution = config_.resolution;
    timer_config.timer_num = config_.timer;
    timer_config.freq_hz = config_.frequency_hz;
    timer_config.clk_cfg = LEDC_AUTO_CLK;
    esp_err_t err = ledc_timer_config(&timer_config);
    if (err != ESP_OK) {
        return err;
    }

    for (size_t i = 0; i < kChannelCount; ++i) {
        ledc_channel_config_t channel_config{};
        channel_config.gpio_num = config_.pins[i];
        channel_config.speed_mode = config_.speed_mode;
        channel_config.channel = config_.channels[i];
        channel_config.intr_type = LEDC_INTR_DISABLE;
        channel_config.timer_sel = config_.timer;
        channel_config.duty = 0;
        channel_config.hpoint = 0;
        err = ledc_channel_config(&channel_config);
        if (err != ESP_OK) {
            return err;
        }
    }

    initialized_ = true;
    return ESP_OK;
}

esp_err_t RgbwPwmEncoder::encode(const RgbwColor &color)
{
    if (!initialized_) {
        return ESP_ERR_INVALID_STATE;
    }

    const std::array<uint8_t, kChannelCount> values{color.red, color.green, color.blue, color.white};
    for (size_t i = 0; i < kChannelCount; ++i) {
        const uint32_t duty = rgbwPwmDuty(values[i], config_.max_duty);
        esp_err_t err = ledc_set_duty(config_.speed_mode, config_.channels[i], duty);
        if (err != ESP_OK) {
            return err;
        }
        err = ledc_update_duty(config_.speed_mode, config_.channels[i]);
        if (err != ESP_OK) {
            return err;
        }
    }

    return ESP_OK;
}
