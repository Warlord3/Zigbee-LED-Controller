#include "LightingTask.h"

#include "LedDriver.h"
#include "LightingEngine.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace
{
    constexpr char kTag[] = "lighting";
    constexpr uint32_t kFrameMs = 25;
    struct LightingUpdate
    {
        LightingState state;
        uint32_t transition_ms;
    };
    QueueHandle_t s_queue = nullptr;
    QueueHandle_t s_indicator_queue = nullptr;
    LightingErrorCallback s_error_callback = nullptr;

    void task(void *argument)
    {
        TaskHandle_t starter = static_cast<TaskHandle_t>(argument);
        LedDriver driver;
        const esp_err_t init_error = driver.initialize();
        xTaskNotify(starter, static_cast<uint32_t>(init_error), eSetValueWithOverwrite);
        if (init_error != ESP_OK)
        {
            ESP_LOGE(kTag, "LED driver initialization failed: %s", esp_err_to_name(init_error));
            vTaskDelete(nullptr);
            return;
        }
        ESP_LOGI(kTag, "Lighting task started");

        LightingState state{};
        int64_t effect_start = esp_timer_get_time();
        bool have_state = false;
        bool log_static = false;
        RgbwColor previous_color{};
        RgbwColor transition_start_color{};
        int64_t transition_start = 0;
        uint32_t transition_ms = 0;
        LightingNetworkIndicator indicator = LightingNetworkIndicator::None;
        int64_t indicator_start = 0;
        esp_err_t previous_error = ESP_OK;
        while (true)
        {
            LightingUpdate update;
            if (xQueueReceive(s_queue, &update, pdMS_TO_TICKS(kFrameMs)) == pdTRUE)
            {
                const LightingState &next = update.state;
                if (!have_state || next.effect != state.effect || next.speed != state.speed)
                {
                    effect_start = esp_timer_get_time();
                    ESP_LOGI(kTag, "Applying effect=%u speed=%u power=%u level=%u",
                             static_cast<unsigned>(next.effect), static_cast<unsigned>(next.speed),
                             next.on ? 1U : 0U, static_cast<unsigned>(next.level));
                }
                state = next;
                transition_start_color = previous_color;
                transition_start = esp_timer_get_time();
                transition_ms = update.transition_ms;
                have_state = true;
                log_static = state.effect == LightingEffect::Static;
            }
            LightingNetworkIndicator next_indicator;
            if (xQueueReceive(s_indicator_queue, &next_indicator, 0) == pdTRUE && next_indicator != indicator)
            {
                indicator = next_indicator;
                indicator_start = esp_timer_get_time();
            }
            if (!have_state)
                continue;

            const auto elapsed = static_cast<uint32_t>((esp_timer_get_time() - effect_start) / 1000);
            const RgbwColor target = lightingRender(state, elapsed);
            const auto transition_elapsed = static_cast<uint32_t>((esp_timer_get_time() - transition_start) / 1000);
            const RgbwColor color = lightingBlend(transition_start_color, target, transition_elapsed, transition_ms);
            RgbwColor output = color;
            const auto indicator_elapsed = static_cast<uint32_t>((esp_timer_get_time() - indicator_start) / 1000);
            const bool showing_indicator = lightingRenderNetworkIndicator(indicator, indicator_elapsed, output);
            if (indicator == LightingNetworkIndicator::Joined && !showing_indicator)
                indicator = LightingNetworkIndicator::None;
            const esp_err_t err = driver.setColor(output, state.color_order);
            if (err != ESP_OK)
            {
                ESP_LOGE(kTag, "Failed to update LED output: %s", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            else if (!showing_indicator && log_static && transition_elapsed >= transition_ms)
            {
                ESP_LOGI(kTag, "Static RGBW (logical, brightness-scaled)=(%u,%u,%u,%u)",
                         static_cast<unsigned>(color.red), static_cast<unsigned>(color.green),
                         static_cast<unsigned>(color.blue), static_cast<unsigned>(color.white));
                log_static = false;
            }
            if (err == ESP_OK)
                previous_color = color;
            if (err != previous_error && s_error_callback != nullptr && s_error_callback(err) == ESP_OK)
            {
                if (err == ESP_OK)
                    ESP_LOGI(kTag, "LED output recovered");
                previous_error = err;
            }
        }
    }
}

esp_err_t lightingTaskStart(LightingErrorCallback callback)
{
    if (s_queue != nullptr)
        return ESP_ERR_INVALID_STATE;
    s_queue = xQueueCreate(1, sizeof(LightingUpdate));
    if (s_queue == nullptr)
        return ESP_ERR_NO_MEM;
    s_indicator_queue = xQueueCreate(1, sizeof(LightingNetworkIndicator));
    if (s_indicator_queue == nullptr)
    {
        vQueueDelete(s_queue);
        s_queue = nullptr;
        return ESP_ERR_NO_MEM;
    }
    s_error_callback = callback;
    if (xTaskCreate(task, "lighting", 4096, xTaskGetCurrentTaskHandle(), 5, nullptr) != pdPASS)
    {
        vQueueDelete(s_queue);
        vQueueDelete(s_indicator_queue);
        s_queue = nullptr;
        s_indicator_queue = nullptr;
        return ESP_ERR_NO_MEM;
    }
    uint32_t result;
    xTaskNotifyWait(0, UINT32_MAX, &result, portMAX_DELAY);
    if (result != ESP_OK)
    {
        vQueueDelete(s_queue);
        vQueueDelete(s_indicator_queue);
        s_queue = nullptr;
        s_indicator_queue = nullptr;
    }

    return static_cast<esp_err_t>(result);
}

esp_err_t lightingTaskSetState(const LightingState &state)
{
    return lightingTaskSetSceneState(state, 0);
}

esp_err_t lightingTaskSetSceneState(const LightingState &state, uint32_t transition_ms)
{
    if (s_queue == nullptr)
        return ESP_ERR_INVALID_STATE;
    const LightingUpdate update{state, transition_ms};
    return xQueueOverwrite(s_queue, &update) == pdPASS ? ESP_OK : ESP_FAIL;
}

esp_err_t lightingTaskSetNetworkIndicator(LightingNetworkIndicator indicator)
{
    if (s_indicator_queue == nullptr)
        return ESP_ERR_INVALID_STATE;
    return xQueueOverwrite(s_indicator_queue, &indicator) == pdPASS ? ESP_OK : ESP_FAIL;
}
