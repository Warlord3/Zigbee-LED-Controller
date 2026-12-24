#include <cassert>
#include <cstring>

#include "ota_boot_check.hpp"
#include "mock_ota_platform.hpp"

namespace
{
    esp_ota_img_states_t state = ESP_OTA_IMG_PENDING_VERIFY;
    esp_err_t state_result = ESP_OK;
    esp_err_t confirm_result = ESP_OK;
    bool task_creation_succeeds = true;
    unsigned confirmations = 0;
    unsigned rollbacks = 0;
    EventBits_t bits = 0;
    TickType_t ticks = 0;
    TaskFunction_t task = nullptr;
}

const char *esp_err_to_name(esp_err_t) { return "error"; }
const esp_partition_t *esp_ota_get_running_partition() { static esp_partition_t partition; return &partition; }
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *out)
{
    *out = state;
    return state_result;
}
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() { ++rollbacks; return ESP_FAIL; }
esp_err_t esp_ota_mark_app_valid_cancel_rollback() { ++confirmations; return confirm_result; }
EventGroupHandle_t xEventGroupCreate() { return &bits; }
void vEventGroupDelete(EventGroupHandle_t) {}
EventBits_t xEventGroupSetBits(EventGroupHandle_t, EventBits_t value) { return bits |= value; }
EventBits_t xEventGroupWaitBits(EventGroupHandle_t, EventBits_t mask, BaseType_t, BaseType_t, TickType_t timeout)
{
    const EventBits_t result = bits & mask;
    bits &= ~mask;
    if (result == 0)
        ticks += timeout;
    return result;
}
TickType_t xTaskGetTickCount() { return ticks; }
BaseType_t xTaskCreate(TaskFunction_t fn, const char *, uint32_t, void *, unsigned, void *)
{
    if (!task_creation_succeeds)
        return pdFALSE;
    task = fn;
    return pdPASS;
}
void vTaskDelete(void *) {}

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (std::strcmp(argv[1], "normal") == 0)
    {
        state = ESP_OTA_IMG_VALID;
        assert(ota_boot_check_start() == ESP_OK && task == nullptr);
        assert(!ota_boot_check_is_trial_boot());
        ota_boot_check_local_ready();
        ota_boot_check_zigbee_ready();
        assert(confirmations == 0 && rollbacks == 0);
    }
    else if (std::strcmp(argv[1], "allocation") == 0)
    {
        task_creation_succeeds = false;
        assert(ota_boot_check_start() == ESP_ERR_NO_MEM && task == nullptr);
        assert(!ota_boot_check_is_trial_boot());
    }
    else if (std::strcmp(argv[1], "state-error") == 0)
    {
        state_result = ESP_FAIL;
        assert(ota_boot_check_start() == ESP_FAIL && task == nullptr);
    }
    else if (std::strcmp(argv[1], "no-metadata") == 0)
    {
        state_result = ESP_ERR_NOT_FOUND;
        assert(ota_boot_check_start() == ESP_OK && task == nullptr);
    }
    else
    {
        assert(ota_boot_check_start() == ESP_OK && task != nullptr);
        assert(ota_boot_check_is_trial_boot());
        if (std::strcmp(argv[1], "timeout-local") != 0)
            ota_boot_check_local_ready();
        if (std::strcmp(argv[1], "timeout-zigbee") != 0)
            ota_boot_check_zigbee_ready();
        if (std::strcmp(argv[1], "failure") == 0)
            ota_boot_check_failed();
        if (std::strcmp(argv[1], "confirm-failure") == 0)
            confirm_result = ESP_FAIL;
        task(nullptr);
        if (std::strcmp(argv[1], "success") == 0)
            assert(confirmations == 1 && rollbacks == 0);
        else if (std::strcmp(argv[1], "confirm-failure") == 0)
            assert(confirmations == 1 && rollbacks == 1);
        else
            assert(confirmations == 0 && rollbacks == 1);
        if (std::strncmp(argv[1], "timeout-", 8) == 0)
            assert(ticks == 60000);
    }
}
