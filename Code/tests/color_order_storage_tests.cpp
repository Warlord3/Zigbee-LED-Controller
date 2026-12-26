#include <cassert>
#include <cstring>

#include "ColorOrder.h"
#include "StateStorage.h"
#include "WhiteTemperature.h"
#include "nvs.h"

namespace
{
bool namespace_exists = false;
bool value_exists[2] = {};
bool fail_read = false;
bool fail_commit = false;
uint8_t stored[2] = {};
uint8_t pending = 0;
unsigned pending_key = 0;
unsigned writes = 0;

unsigned keyIndex(const char *key)
{
    if (std::strcmp(key, "color_order") == 0)
        return 0;
    assert(std::strcmp(key, "white_temp") == 0);
    return 1;
}
}

esp_err_t nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle)
{
    assert(std::strcmp(name, "rgbw") == 0);
    if (mode == NVS_READONLY && !namespace_exists)
        return ESP_ERR_NVS_NOT_FOUND;
    *handle = 1;
    return ESP_OK;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    assert(handle == 1);
    const unsigned index = keyIndex(key);
    if (fail_read)
        return ESP_FAIL;
    if (!value_exists[index])
        return ESP_ERR_NVS_NOT_FOUND;
    *value = stored[index];
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == 1);
    pending_key = keyIndex(key);
    ++writes;
    pending = value;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1);
    if (fail_commit)
        return ESP_FAIL;
    stored[pending_key] = pending;
    namespace_exists = value_exists[pending_key] = true;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    assert(handle == 1);
}

int main()
{
    uint8_t order = static_cast<uint8_t>(ColorOrder::Grbw);
    uint8_t temperature = static_cast<uint8_t>(WhiteTemperature::Warm);
    assert(loadColorOrder(&order) == ESP_OK && order == 1);
    assert(loadWhiteTemperature(&temperature) == ESP_OK && temperature == 0);
    namespace_exists = true;
    assert(loadColorOrder(&order) == ESP_OK && order == 1);
    assert(loadWhiteTemperature(&temperature) == ESP_OK && temperature == 0);

    assert(saveColorOrder(0) == ESP_OK);
    order = 1;
    assert(loadColorOrder(&order) == ESP_OK && order == 0);
    assert(saveColorOrder(1) == ESP_OK);
    order = 0;
    assert(loadColorOrder(&order) == ESP_OK && order == 1);
    for (uint8_t preset = 0; preset <= 2; ++preset)
    {
        assert(saveWhiteTemperature(preset) == ESP_OK);
        temperature = 255;
        assert(loadWhiteTemperature(&temperature) == ESP_OK && temperature == preset);
    }
    assert(loadColorOrder(&order) == ESP_OK && order == 1);

    const unsigned previous_writes = writes;
    assert(saveColorOrder(2) == ESP_ERR_INVALID_ARG && writes == previous_writes);
    assert(saveWhiteTemperature(3) == ESP_ERR_INVALID_ARG && writes == previous_writes);
    stored[0] = 2;
    assert(loadColorOrder(&order) == ESP_ERR_INVALID_STATE);
    stored[0] = 1;
    stored[1] = 3;
    assert(loadWhiteTemperature(&temperature) == ESP_ERR_INVALID_STATE);
    stored[1] = 2;
    fail_read = true;
    assert(loadColorOrder(&order) == ESP_FAIL);
    assert(loadWhiteTemperature(&temperature) == ESP_FAIL);
    fail_read = false;
    fail_commit = true;
    assert(saveColorOrder(0) == ESP_FAIL && stored[0] == 1);
    assert(saveWhiteTemperature(0) == ESP_FAIL && stored[1] == 2);
}
