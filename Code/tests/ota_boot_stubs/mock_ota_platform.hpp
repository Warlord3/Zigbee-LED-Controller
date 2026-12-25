#pragma once

#include <cstdint>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
constexpr esp_err_t ESP_FAIL = -1;
constexpr esp_err_t ESP_ERR_NO_MEM = 0x101;
constexpr esp_err_t ESP_ERR_NOT_FOUND = 0x105;
constexpr esp_err_t ESP_ERR_INVALID_SIZE = 0x104;
constexpr esp_err_t ESP_ERR_INVALID_STATE = 0x103;
constexpr esp_err_t ESP_ERR_INVALID_RESPONSE = 0x108;
constexpr esp_err_t ESP_ERR_NOT_SUPPORTED = 0x106;

struct esp_partition_t { uint32_t size; };
enum esp_ota_img_states_t { ESP_OTA_IMG_VALID, ESP_OTA_IMG_PENDING_VERIFY };
using esp_ota_handle_t = unsigned;
constexpr size_t OTA_SIZE_UNKNOWN = 0;
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *);
esp_err_t esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *);
esp_err_t esp_ota_abort(esp_ota_handle_t);
esp_err_t esp_ota_write(esp_ota_handle_t, const void *, size_t);
esp_err_t esp_ota_end(esp_ota_handle_t);
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *);
void esp_restart();

using EventBits_t = uint32_t;
using TickType_t = uint32_t;
using EventGroupHandle_t = void *;
using BaseType_t = int;
using TaskFunction_t = void (*)(void *);

constexpr BaseType_t pdTRUE = 1;
constexpr BaseType_t pdFALSE = 0;
constexpr BaseType_t pdPASS = 1;
#define pdMS_TO_TICKS(ms) (ms)
#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1
inline std::vector<std::string> test_logs;
inline void testLog(const char *format, ...)
{
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    test_logs.emplace_back(buffer);
}
#define ESP_LOGE(tag, ...) testLog(__VA_ARGS__)
#define ESP_LOGI(tag, ...) testLog(__VA_ARGS__)
#define ESP_LOGW(tag, ...) testLog(__VA_ARGS__)

const char *esp_err_to_name(esp_err_t err);
const esp_partition_t *esp_ota_get_running_partition();
esp_err_t esp_ota_get_state_partition(const esp_partition_t *, esp_ota_img_states_t *);
esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot();
esp_err_t esp_ota_mark_app_valid_cancel_rollback();
EventGroupHandle_t xEventGroupCreate();
void vEventGroupDelete(EventGroupHandle_t);
EventBits_t xEventGroupSetBits(EventGroupHandle_t, EventBits_t);
EventBits_t xEventGroupWaitBits(EventGroupHandle_t, EventBits_t, BaseType_t, BaseType_t, TickType_t);
TickType_t xTaskGetTickCount();
BaseType_t xTaskCreate(TaskFunction_t, const char *, uint32_t, void *, unsigned, void *);
void vTaskDelete(void *);
