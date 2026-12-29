#include "button_events.hpp"
#include "ota_boot_check.hpp"
#include "ZigbeeManager.h"
#include "zigbee_ota.hpp"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{

    constexpr gpio_num_t kButtonPins[] = {GPIO_NUM_16, GPIO_NUM_17};
    constexpr gpio_num_t kNetworkResetButtonPin = GPIO_NUM_9;
    constexpr uint32_t kButtonPollIntervalMs = 10;
    constexpr ButtonTiming kButtonTiming{30, 350, 800};
    constexpr ButtonTiming kNetworkResetButtonTiming{30, 350, 3000};
    constexpr char kTag[] = "rgbw-controller";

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
        zigbee_report_button_event(button_index, event);
    }

    ButtonEvents buttons[] = {
        ButtonEvents(0, kButtonTiming, reportButtonEvent, nullptr),
        ButtonEvents(1, kButtonTiming, reportButtonEvent, nullptr),
    };

    void handleNetworkResetButton(uint8_t, ButtonEvent event, void *)
    {
        if (event == ButtonEvent::LongPress)
            zigbee_leave_network();
    }

    ButtonEvents network_reset_button(0, kNetworkResetButtonTiming, handleNetworkResetButton, nullptr);

    void buttonTask(void *)
    {
        while (true)
        {
            const uint32_t now_ms = static_cast<uint32_t>(esp_log_timestamp());
            for (size_t i = 0; i < 2; ++i)
            {
                buttons[i].update(now_ms, gpio_get_level(kButtonPins[i]) != 0);
            }
            network_reset_button.update(now_ms, gpio_get_level(kNetworkResetButtonPin) == 0);
            vTaskDelay(pdMS_TO_TICKS(kButtonPollIntervalMs));
        }
    }

} // namespace

extern "C" void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_INFO);
#if CONFIG_LOG_MAXIMUM_LEVEL > 3
    esp_log_level_set(kTag, ESP_LOG_DEBUG);
#endif
    ESP_LOGI(kTag, "Current firmware version: %s, OTA file version: %lu (0x%08lx)", RGBW_VERSION_STRING,
             static_cast<unsigned long>(kOtaFileVersion), static_cast<unsigned long>(kOtaFileVersion));
    ESP_ERROR_CHECK(ota_boot_check_start());
    gpio_config_t config{};
    config.pin_bit_mask = (1ULL << kButtonPins[0]) | (1ULL << kButtonPins[1]);
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_ENABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
    config.pin_bit_mask = 1ULL << kNetworkResetButtonPin;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
    ESP_ERROR_CHECK(zigbee_app_start());
    ESP_ERROR_CHECK(xTaskCreate(buttonTask, "button_events", 3072, nullptr, 5, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    ota_boot_check_local_ready();
}
