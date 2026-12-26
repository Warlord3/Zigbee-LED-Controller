#include <cassert>
#include <cstring>

#include "ColorOrder.h"
#include "StateStorage.h"
#include "nvs.h"

namespace
{
bool namespace_exists = false;
bool value_exists = false;
bool fail_read = false;
bool fail_commit = false;
uint8_t stored = 0;
uint8_t pending = 0;
unsigned writes = 0;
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
    assert(handle == 1 && std::strcmp(key, "color_order") == 0);
    if (fail_read)
        return ESP_FAIL;
    if (!value_exists)
        return ESP_ERR_NVS_NOT_FOUND;
    *value = stored;
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == 1 && std::strcmp(key, "color_order") == 0);
    ++writes;
    pending = value;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1);
    if (fail_commit)
        return ESP_FAIL;
    stored = pending;
    namespace_exists = value_exists = true;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    assert(handle == 1);
}

int main()
{
    uint8_t order = static_cast<uint8_t>(ColorOrder::Grbw);
    assert(loadColorOrder(&order) == ESP_OK && order == 1);
    namespace_exists = true;
    assert(loadColorOrder(&order) == ESP_OK && order == 1);

    assert(saveColorOrder(0) == ESP_OK);
    order = 1;
    assert(loadColorOrder(&order) == ESP_OK && order == 0);
    assert(saveColorOrder(1) == ESP_OK);
    order = 0;
    assert(loadColorOrder(&order) == ESP_OK && order == 1);

    const unsigned previous_writes = writes;
    assert(saveColorOrder(2) == ESP_ERR_INVALID_ARG && writes == previous_writes);
    stored = 2;
    assert(loadColorOrder(&order) == ESP_ERR_INVALID_STATE);
    stored = 1;
    fail_read = true;
    assert(loadColorOrder(&order) == ESP_FAIL);
    fail_read = false;
    fail_commit = true;
    assert(saveColorOrder(0) == ESP_FAIL && stored == 1);
}
