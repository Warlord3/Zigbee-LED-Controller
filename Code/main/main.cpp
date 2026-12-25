#include "button_events.hpp"
#include "ota_boot_check.hpp"
#include "rgbw_led.hpp"
#include "rgbw_pwm_encoder.hpp"
#include "zigbee_app.hpp"
#include "zigbee_ota.hpp"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{

    constexpr gpio_num_t kLedPins[] = {
        GPIO_NUM_19,
        GPIO_NUM_18,
        GPIO_NUM_3,
        GPIO_NUM_2,
    };
    constexpr gpio_num_t kButtonPins[] = {GPIO_NUM_16, GPIO_NUM_17};
    constexpr uint32_t kButtonPollIntervalMs = 10;
    constexpr ButtonTiming kButtonTiming{30, 350, 800};
    constexpr char kTag[] = "rgbw-controller";

    RgbwPwmConfig makePwmConfig()
    {
        RgbwPwmConfig config{};
        config.pins[0] = kLedPins[0];
        config.pins[1] = kLedPins[1];
        config.pins[2] = kLedPins[2];
        config.pins[3] = kLedPins[3];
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

    RgbwPwmEncoder pwm_encoder(makePwmConfig());
    RgbwLed led(pwm_encoder);

    void reportButtonEvent(uint8_t button_index, ButtonEvent event, void *)
    {
        const char *event_name = "unknown";
        switch (event)
        {
        case ButtonEvent::SinglePress:
            event_name = "single";
            break;
        case ButtonEvent::DoublePress:
            event_name = "double";
            break;
        case ButtonEvent::LongPress:
            event_name = "long";
            break;
        }
        ESP_LOGI(kTag, "Button %u: %s press", static_cast<unsigned>(button_index + 1), event_name);
    }

    ButtonEvents buttons[] = {
        ButtonEvents(0, kButtonTiming, reportButtonEvent, nullptr),
        ButtonEvents(1, kButtonTiming, reportButtonEvent, nullptr),
    };

    void buttonTask(void *)
    {
        while (true)
        {
            const uint32_t now_ms = static_cast<uint32_t>(esp_log_timestamp());
            for (size_t i = 0; i < 2; ++i)
            {
                buttons[i].update(now_ms, gpio_get_level(kButtonPins[i]) == 0);
            }
            vTaskDelay(pdMS_TO_TICKS(kButtonPollIntervalMs));
        }
    }

} // namespace

extern "C" void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_INFO);
    esp_log_level_set(kTag, ESP_LOG_DEBUG);
    ESP_LOGI(kTag, "Current firmware version: %lu (0x%08lx)",
             static_cast<unsigned long>(kOtaFileVersion), static_cast<unsigned long>(kOtaFileVersion));
    ESP_ERROR_CHECK(ota_boot_check_start());
    ESP_ERROR_CHECK(pwm_encoder.initialize());
    ESP_ERROR_CHECK(led.setColor({0, 0, 0, 0}));
    gpio_config_t config{};
    config.pin_bit_mask = (1ULL << kButtonPins[0]) | (1ULL << kButtonPins[1]);
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(zigbee_app_start(led));
    ESP_ERROR_CHECK(xTaskCreate(buttonTask, "button_events", 3072, nullptr, 5, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    ota_boot_check_local_ready();
}
