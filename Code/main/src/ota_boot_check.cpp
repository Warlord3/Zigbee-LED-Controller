#include "ota_boot_check.hpp"

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "OTA boot verification requires bootloader rollback support"
#endif

namespace
{
    constexpr char kTag[] = "ota-boot";
    constexpr EventBits_t kLocalReady = 1U << 0;
    constexpr EventBits_t kZigbeeReady = 1U << 1;
    constexpr EventBits_t kFailed = 1U << 2;
    constexpr EventBits_t kAllEvents = kLocalReady | kZigbeeReady | kFailed;
    constexpr uint32_t kTimeoutMs = 60000;
    EventGroupHandle_t events = nullptr;

    void rollback()
    {
        ESP_LOGE(kTag, "First-boot verification failed; rolling back");
        const esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGE(kTag, "Rollback could not be started: %s; serial recovery may be required",
                 esp_err_to_name(err));
    }

    void verificationTask(void *)
    {
        const TickType_t timeout = pdMS_TO_TICKS(kTimeoutMs);
        const TickType_t started = xTaskGetTickCount();
        EventBits_t observed = 0;
        while ((observed & (kLocalReady | kZigbeeReady)) != (kLocalReady | kZigbeeReady) &&
               (observed & kFailed) == 0)
        {
            const TickType_t elapsed = xTaskGetTickCount() - started;
            if (elapsed >= timeout)
                break;
            observed |= xEventGroupWaitBits(events, kAllEvents, pdTRUE, pdFALSE, timeout - elapsed);
        }

        if ((observed & kFailed) != 0 ||
            (observed & (kLocalReady | kZigbeeReady)) != (kLocalReady | kZigbeeReady))
        {
            rollback();
        }
        else
        {
            const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            if (err == ESP_OK)
                ESP_LOGI(kTag, "First-boot verification succeeded");
            else
            {
                ESP_LOGE(kTag, "Failed to confirm firmware: %s", esp_err_to_name(err));
                rollback();
            }
        }
        vTaskDelete(nullptr);
    }

    void signal(EventBits_t bit)
    {
        if (events != nullptr)
            xEventGroupSetBits(events, bit);
    }
}

esp_err_t ota_boot_check_start()
{
    esp_ota_img_states_t state;
    const esp_err_t err = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state);
    if (err == ESP_ERR_NOT_FOUND)
        return ESP_OK;
    if (err != ESP_OK)
        return err;
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
        return ESP_OK;

    events = xEventGroupCreate();
    if (events == nullptr)
        return ESP_ERR_NO_MEM;
    if (xTaskCreate(verificationTask, "ota_boot_check", 3072, nullptr, 5, nullptr) != pdPASS)
    {
        vEventGroupDelete(events);
        events = nullptr;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool ota_boot_check_is_trial_boot()
{
    return events != nullptr;
}

void ota_boot_check_local_ready()
{
    signal(kLocalReady);
}

void ota_boot_check_zigbee_ready()
{
    signal(kZigbeeReady);
}

void ota_boot_check_failed()
{
    signal(kFailed);
}
