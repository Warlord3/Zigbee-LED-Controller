#include "StateStorage.h"

#include "ColorOrder.h"
#include "WhiteTemperature.h"
#include "nvs.h"

namespace
{
constexpr char kStateNvsNamespace[] = "rgbw";
constexpr char kColorOrderNvsKey[] = "color_order";
constexpr char kWhiteTemperatureNvsKey[] = "white_temp";
}

esp_err_t loadNvsByte(const char *key, uint8_t *value)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kStateNvsNamespace, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return ESP_OK;
    if (err != ESP_OK)
        return err;
    err = nvs_get_u8(handle, key, value);
    nvs_close(handle);
    return err;
}

esp_err_t saveNvsByte(const char *key, uint8_t value)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kStateNvsNamespace, NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;
    err = nvs_set_u8(handle, key, value);
    if (err == ESP_OK)
        err = nvs_commit(handle);
    nvs_close(handle);
    return err;
}

esp_err_t loadColorOrder(uint8_t *order)
{
    const esp_err_t err = loadNvsByte(kColorOrderNvsKey, order);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
        return err;
    return validColorOrder(*order) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t saveColorOrder(uint8_t order)
{
    if (!validColorOrder(order))
        return ESP_ERR_INVALID_ARG;
    return saveNvsByte(kColorOrderNvsKey, order);
}

esp_err_t loadWhiteTemperature(uint8_t *temperature)
{
    const esp_err_t err = loadNvsByte(kWhiteTemperatureNvsKey, temperature);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
        return err;
    return validWhiteTemperature(*temperature) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t saveWhiteTemperature(uint8_t temperature)
{
    if (!validWhiteTemperature(temperature))
        return ESP_ERR_INVALID_ARG;
    return saveNvsByte(kWhiteTemperatureNvsKey, temperature);
}
