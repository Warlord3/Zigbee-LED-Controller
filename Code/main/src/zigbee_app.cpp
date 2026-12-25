#include "zigbee_app.hpp"

#include <cmath>
#include <cstdint>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_zigbee.h"
#include "rgbw_color_math.hpp"
#include "ota_boot_check.hpp"
#include "zigbee_firmware_version.hpp"
#include "zigbee_ota.hpp"
#include "ezbee/zha.h"

namespace
{

    constexpr char kTag[] = "zigbee-rgbw";
    constexpr uint8_t kLightEndpoint = 10;
    constexpr uint8_t kRgbwExtensionEndpoint = 11;
    constexpr uint16_t kRgbwClusterId = 0xFC00;
    constexpr uint16_t kWhiteLevelAttributeId = 0x0000;
    constexpr uint16_t kCustomDeviceId = 0xFFFF;
    constexpr uint8_t kMaxChildren = 10;
    constexpr uint8_t kDefaultLevel = 254;
    constexpr uint16_t kDefaultX = 0x616B;
    constexpr uint16_t kDefaultY = 0x607D;
    constexpr uint16_t kMinColorTemperatureMireds = 153;
    constexpr uint16_t kMaxColorTemperatureMireds = 500;
    constexpr uint16_t kDefaultColorTemperatureMireds = 250;
    constexpr char kStateNvsNamespace[] = "rgbw";
    constexpr char kPowerOnNvsKey[] = "power_on";
    constexpr char kStartupOnOffNvsKey[] = "startup_on_off";
    constexpr uint8_t kManufacturerName[] = {
        14,
        'J',
        'a',
        'n',
        ' ',
        'E',
        'r',
        'i',
        'c',
        ' ',
        'T',
        'r',
        'a',
        'u',
        't',
    };
    constexpr uint8_t kModelIdentifier[] = {
        15,
        'R',
        'G',
        'B',
        'W',
        '-',
        'C',
        'o',
        'n',
        't',
        'r',
        'o',
        'l',
        'l',
        'e',
        'r',
    };
    constexpr uint8_t kSerialNumberLength = 12;
    uint8_t s_serial_number[kSerialNumberLength + 1] = {kSerialNumberLength};
    constexpr auto kSoftwareBuildId = zigbeeFirmwareVersion(kOtaFileVersion);
    constexpr uint8_t kDefaultName[] = {
        15,
        'R',
        'G',
        'B',
        'W',
        ' ',
        'C',
        'o',
        'n',
        't',
        'r',
        'o',
        'l',
        'l',
        'e',
        'r',
    };
    constexpr uint32_t kAllZigbeeChannels = 0x00000800U;
    constexpr uint8_t kMinimumJoinLqi = 30;
    constexpr uint64_t kSteeringRetryDelayUs = 1000000;

    RgbwLed *s_led = nullptr;
    bool s_power_on = false;
    uint8_t s_startup_on_off = EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_PREVIOUS_ON_OFF;
    bool s_use_hue_saturation = false;
    bool s_use_color_temperature = false;
    uint8_t s_level = kDefaultLevel;
    uint8_t s_white = 0;
    uint8_t s_hue = 0;
    uint8_t s_saturation = 0;
    uint16_t s_x = kDefaultX;
    uint16_t s_y = kDefaultY;
    uint16_t s_color_temperature_mireds = kDefaultColorTemperatureMireds;
    ezb_zcl_cluster_desc_t s_color_control_cluster = nullptr;
    esp_timer_handle_t s_steering_retry_timer = nullptr;

    uint8_t clampByte(float value)
    {
        if (value <= 0.0F)
        {
            return 0;
        }
        if (value >= 255.0F)
        {
            return UINT8_MAX;
        }
        return static_cast<uint8_t>(value + 0.5F);
    }

    float gammaCorrect(float value)
    {
        if (value <= 0.0031308F)
        {
            return value * 12.92F;
        }
        return 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
    }

    RgbwColor xyToRgb(uint16_t x_value, uint16_t y_value)
    {
        const float x = static_cast<float>(x_value) / UINT16_MAX;
        const float y = static_cast<float>(y_value) / UINT16_MAX;
        if (y <= 0.0F || x + y > 1.0F)
        {
            return {0, 0, 0, s_white};
        }

        constexpr float luminance = 1.0F;
        const float X = x * luminance / y;
        const float Z = (1.0F - x - y) * luminance / y;
        const float red = 3.2406F * X - 1.5372F * luminance - 0.4986F * Z;
        const float green = -0.9689F * X + 1.8758F * luminance + 0.0415F * Z;
        const float blue = 0.0557F * X - 0.2040F * luminance + 1.0570F * Z;
        const float maximum = fmaxf(red, fmaxf(green, blue));
        if (maximum <= 0.0F)
        {
            return {0, 0, 0, s_white};
        }

        const float scale = 1.0F / maximum;
        return {
            clampByte(gammaCorrect(red * scale) * 255.0F),
            clampByte(gammaCorrect(green * scale) * 255.0F),
            clampByte(gammaCorrect(blue * scale) * 255.0F),
            s_white,
        };
    }

    bool validXy(uint16_t x_value, uint16_t y_value)
    {
        return y_value != 0 && static_cast<uint32_t>(x_value) + y_value <= UINT16_MAX;
    }

    ezb_err_t setColorControlAttribute(ezb_zcl_cluster_desc_t cluster, uint16_t attr_id, const void *value)
    {
        ezb_zcl_attr_desc_t attribute =
            ezb_zcl_cluster_get_attr_desc(cluster, attr_id, EZB_ZCL_STD_MANUF_CODE);
        if (attribute == EZB_INVALID_ZCL_ATTR_DESC)
        {
            return ezb_zcl_color_control_cluster_desc_add_attr(cluster, attr_id, value);
        }
        return ezb_zcl_attr_desc_set_value(attribute, value);
    }

    ezb_err_t setOnOffAttribute(ezb_zcl_cluster_desc_t cluster, uint16_t attr_id, const void *value)
    {
        ezb_zcl_attr_desc_t attribute =
            ezb_zcl_cluster_get_attr_desc(cluster, attr_id, EZB_ZCL_STD_MANUF_CODE);
        if (attribute == EZB_INVALID_ZCL_ATTR_DESC)
        {
            return ezb_zcl_on_off_cluster_desc_add_attr(cluster, attr_id, value);
        }
        return ezb_zcl_attr_desc_set_value(attribute, value);
    }

    esp_err_t applyColor(const RgbwColor &color)
    {
        if (s_led == nullptr)
        {
            return ESP_ERR_INVALID_STATE;
        }
        const uint16_t level = s_power_on ? s_level : 0;
        const RgbwColor output{
            static_cast<uint8_t>((static_cast<uint16_t>(color.red) * level) / kDefaultLevel),
            static_cast<uint8_t>((static_cast<uint16_t>(color.green) * level) / kDefaultLevel),
            static_cast<uint8_t>((static_cast<uint16_t>(color.blue) * level) / kDefaultLevel),
            static_cast<uint8_t>((static_cast<uint16_t>(s_white) * level) / kDefaultLevel),
        };
        return s_led->setColor(output);
    }

    esp_err_t applyCurrentColor()
    {
        if (s_use_color_temperature)
        {
            return applyColor(rgbwColorFromMireds(s_color_temperature_mireds, s_white));
        }
        return applyColor(s_use_hue_saturation
                              ? rgbwColorFromHueSaturation(s_hue, s_saturation, s_white)
                              : xyToRgb(s_x, s_y));
    }

    esp_err_t loadNvsByte(const char *key, uint8_t *value)
    {
        nvs_handle_t handle;
        esp_err_t err = nvs_open(kStateNvsNamespace, NVS_READONLY, &handle);
        if (err == ESP_ERR_NVS_NOT_FOUND)
        {
            return ESP_OK;
        }
        if (err != ESP_OK)
        {
            return err;
        }

        err = nvs_get_u8(handle, key, value);
        nvs_close(handle);
        return err;
    }

    esp_err_t saveNvsByte(const char *key, uint8_t value)
    {
        nvs_handle_t handle;
        esp_err_t err = nvs_open(kStateNvsNamespace, NVS_READWRITE, &handle);
        if (err != ESP_OK)
        {
            return err;
        }

        err = nvs_set_u8(handle, key, value);
        if (err == ESP_OK)
        {
            err = nvs_commit(handle);
        }
        nvs_close(handle);
        return err;
    }

    esp_err_t loadStartupState()
    {
        uint8_t stored_power = 0;
        esp_err_t err = loadNvsByte(kPowerOnNvsKey, &stored_power);
        if (err == ESP_OK)
        {
            if (stored_power > 1)
            {
                return ESP_ERR_INVALID_STATE;
            }
            s_power_on = stored_power != 0;
        }
        else if (err != ESP_ERR_NVS_NOT_FOUND)
        {
            return err;
        }

        err = loadNvsByte(kStartupOnOffNvsKey, &s_startup_on_off);
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
        {
            return err;
        }

        bool startup_power_on = s_power_on;
        switch (s_startup_on_off)
        {
        case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_ON_OFF_TO_OFF:
            startup_power_on = false;
            break;
        case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_ON_OFF_TO_ON:
            startup_power_on = true;
            break;
        case EZB_ZCL_ON_OFF_START_UP_ON_OFF_TOGGLE_PREVIOUS_ON_OFF:
            startup_power_on = !s_power_on;
            break;
        case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_PREVIOUS_ON_OFF:
            break;
        default:
            return ESP_ERR_INVALID_STATE;
        }

        if (startup_power_on != s_power_on)
        {
            ESP_RETURN_ON_ERROR(saveNvsByte(kPowerOnNvsKey, startup_power_on ? 1U : 0U),
                                kTag, "Failed to save startup On/Off state");
            s_power_on = startup_power_on;
        }
        return ESP_OK;
    }

    void handleAttribute(ezb_zcl_set_attr_value_message_t *message)
    {
        if (message == nullptr)
        {
            ESP_LOGE(kTag, "Received an empty Zigbee attribute message");
            return;
        }

        message->out.result = EZB_ZCL_STATUS_SUCCESS;
        ESP_LOGD(kTag,
                 "Zigbee attribute message: endpoint=%u cluster=0x%04x attribute=0x%04x type=%u status=%u",
                 static_cast<unsigned>(message->info.dst_ep),
                 static_cast<unsigned>(message->info.cluster_id),
                 static_cast<unsigned>(message->in.attribute.id),
                 static_cast<unsigned>(message->in.attribute.data.type),
                 static_cast<unsigned>(message->info.status));
        if (message->info.status != EZB_ZCL_STATUS_SUCCESS)
        {
            message->out.result = message->info.status;
            ESP_LOGD(kTag, "Zigbee attribute rejected: result=%u",
                     static_cast<unsigned>(message->out.result));
            return;
        }

        const ezb_zcl_attribute_t &attribute = message->in.attribute;
        if (attribute.data.value == nullptr)
        {
            message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
            ESP_LOGD(kTag, "Zigbee attribute rejected: null value, result=%u",
                     static_cast<unsigned>(message->out.result));
            return;
        }

        bool changed = false;
        if (message->info.dst_ep == kLightEndpoint)
        {
            if (message->info.cluster_id == EZB_ZCL_CLUSTER_ID_ON_OFF &&
                attribute.id == EZB_ZCL_ATTR_ON_OFF_ON_OFF_ID)
            {
                if (attribute.data.type != EZB_ZCL_ATTR_TYPE_BOOL)
                {
                    message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                    ESP_LOGD(kTag, "Zigbee on/off rejected: type=%u result=%u",
                             static_cast<unsigned>(attribute.data.type),
                             static_cast<unsigned>(message->out.result));
                    return;
                }
                const bool next_power_on = *static_cast<const bool *>(attribute.data.value);
                if (next_power_on != s_power_on)
                {
                    const esp_err_t err = saveNvsByte(kPowerOnNvsKey, next_power_on ? 1U : 0U);
                    if (err != ESP_OK)
                    {
                        ESP_LOGE(kTag, "Failed to save Zigbee power state: %s", esp_err_to_name(err));
                        message->out.result = EZB_ZCL_STATUS_FAIL;
                        return;
                    }
                    s_power_on = next_power_on;
                }
                ESP_LOGD(kTag, "Zigbee on/off value=%u", s_power_on ? 1U : 0U);
                changed = true;
            }
            else if (message->info.cluster_id == EZB_ZCL_CLUSTER_ID_ON_OFF &&
                     attribute.id == EZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF_ID)
            {
                if (attribute.data.type != EZB_ZCL_ATTR_TYPE_ENUM8)
                {
                    message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                    ESP_LOGD(kTag, "Zigbee startup On/Off rejected: type=%u result=%u",
                             static_cast<unsigned>(attribute.data.type),
                             static_cast<unsigned>(message->out.result));
                    return;
                }

                const uint8_t requested_startup = *static_cast<const uint8_t *>(attribute.data.value);
                switch (requested_startup)
                {
                case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_ON_OFF_TO_OFF:
                case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_ON_OFF_TO_ON:
                case EZB_ZCL_ON_OFF_START_UP_ON_OFF_TOGGLE_PREVIOUS_ON_OFF:
                case EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_PREVIOUS_ON_OFF:
                    break;
                default:
                    message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                    ESP_LOGD(kTag, "Zigbee startup On/Off rejected: value=%u result=%u",
                             static_cast<unsigned>(requested_startup),
                             static_cast<unsigned>(message->out.result));
                    return;
                }

                if (requested_startup != s_startup_on_off)
                {
                    const esp_err_t err = saveNvsByte(kStartupOnOffNvsKey, requested_startup);
                    if (err != ESP_OK)
                    {
                        ESP_LOGE(kTag, "Failed to save Zigbee startup On/Off setting: %s",
                                 esp_err_to_name(err));
                        message->out.result = EZB_ZCL_STATUS_FAIL;
                        return;
                    }
                    s_startup_on_off = requested_startup;
                }
                ESP_LOGI(kTag, "Zigbee startup On/Off set to 0x%02x",
                         static_cast<unsigned>(s_startup_on_off));
            }
            else if (message->info.cluster_id == EZB_ZCL_CLUSTER_ID_LEVEL &&
                     attribute.id == EZB_ZCL_ATTR_LEVEL_CURRENT_LEVEL_ID)
            {
                if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT8)
                {
                    message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                    ESP_LOGD(kTag, "Zigbee level rejected: type=%u result=%u",
                             static_cast<unsigned>(attribute.data.type),
                             static_cast<unsigned>(message->out.result));
                    return;
                }
                const uint8_t requested_level = *static_cast<const uint8_t *>(attribute.data.value);
                s_level = requested_level > kDefaultLevel ? kDefaultLevel : requested_level;
                ESP_LOGD(kTag, "Zigbee level value=%u requested=%u",
                         static_cast<unsigned>(s_level),
                         static_cast<unsigned>(requested_level));
                changed = true;
            }
            else if (message->info.cluster_id == EZB_ZCL_CLUSTER_ID_COLOR_CONTROL)
            {
                if (attribute.id == EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_X_ID)
                {
                    if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT16)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                        ESP_LOGD(kTag, "Zigbee current-X rejected: type=%u result=%u",
                                 static_cast<unsigned>(attribute.data.type),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    const uint16_t next_x = *static_cast<const uint16_t *>(attribute.data.value);
                    if (!validXy(next_x, s_y))
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                        ESP_LOGD(kTag, "Zigbee current-X rejected: value=%u result=%u",
                                 static_cast<unsigned>(next_x),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    s_x = next_x;
                    s_use_hue_saturation = false;
                    s_use_color_temperature = false;
                    ESP_LOGD(kTag, "Zigbee current-X value=%u", static_cast<unsigned>(s_x));
                    changed = true;
                }
                else if (attribute.id == EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_Y_ID)
                {
                    if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT16)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                        ESP_LOGD(kTag, "Zigbee current-Y rejected: type=%u result=%u",
                                 static_cast<unsigned>(attribute.data.type),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    const uint16_t next_y = *static_cast<const uint16_t *>(attribute.data.value);
                    if (!validXy(s_x, next_y))
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                        ESP_LOGD(kTag, "Zigbee current-Y rejected: value=%u result=%u",
                                 static_cast<unsigned>(next_y),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    s_y = next_y;
                    s_use_hue_saturation = false;
                    s_use_color_temperature = false;
                    ESP_LOGD(kTag, "Zigbee current-Y value=%u", static_cast<unsigned>(s_y));
                    changed = true;
                }
                else if (attribute.id == EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID)
                {
                    if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT8)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                        ESP_LOGD(kTag, "Zigbee hue rejected: type=%u result=%u",
                                 static_cast<unsigned>(attribute.data.type),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    const uint8_t next_hue = *static_cast<const uint8_t *>(attribute.data.value);
                    if (next_hue > 254)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                        ESP_LOGD(kTag, "Zigbee hue rejected: value=%u result=%u",
                                 static_cast<unsigned>(next_hue),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    s_hue = next_hue;
                    s_use_hue_saturation = true;
                    s_use_color_temperature = false;
                    ESP_LOGD(kTag, "Zigbee hue value=%u", static_cast<unsigned>(s_hue));
                    changed = true;
                }
                else if (attribute.id == EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID)
                {
                    if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT8)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                        ESP_LOGD(kTag, "Zigbee saturation rejected: type=%u result=%u",
                                 static_cast<unsigned>(attribute.data.type),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    const uint8_t next_saturation = *static_cast<const uint8_t *>(attribute.data.value);
                    if (next_saturation > 254)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                        ESP_LOGD(kTag, "Zigbee saturation rejected: value=%u result=%u",
                                 static_cast<unsigned>(next_saturation),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    s_saturation = next_saturation;
                    s_use_hue_saturation = true;
                    s_use_color_temperature = false;
                    ESP_LOGD(kTag, "Zigbee saturation value=%u",
                             static_cast<unsigned>(s_saturation));
                    changed = true;
                }
                else if (attribute.id == EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_MIREDS_ID)
                {
                    if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT16)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                        ESP_LOGD(kTag, "Zigbee color temperature rejected: type=%u result=%u",
                                 static_cast<unsigned>(attribute.data.type),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    const uint16_t next_mireds = *static_cast<const uint16_t *>(attribute.data.value);
                    if (next_mireds < kMinColorTemperatureMireds ||
                        next_mireds > kMaxColorTemperatureMireds)
                    {
                        message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                        ESP_LOGD(kTag, "Zigbee color temperature rejected: value=%u result=%u",
                                 static_cast<unsigned>(next_mireds),
                                 static_cast<unsigned>(message->out.result));
                        return;
                    }
                    s_color_temperature_mireds = next_mireds;
                    s_use_hue_saturation = false;
                    s_use_color_temperature = true;
                    ESP_LOGD(kTag, "Zigbee color temperature value=%u mireds",
                             static_cast<unsigned>(s_color_temperature_mireds));
                    changed = true;
                }
            }
        }
        else if (message->info.dst_ep == kRgbwExtensionEndpoint &&
                 message->info.cluster_id == kRgbwClusterId &&
                 attribute.id == kWhiteLevelAttributeId)
        {
            if (attribute.data.type != EZB_ZCL_ATTR_TYPE_UINT8)
            {
                message->out.result = EZB_ZCL_STATUS_INVALID_TYPE;
                ESP_LOGD(kTag, "Zigbee white rejected: type=%u result=%u",
                         static_cast<unsigned>(attribute.data.type),
                         static_cast<unsigned>(message->out.result));
                return;
            }
            s_white = *static_cast<const uint8_t *>(attribute.data.value);
            ESP_LOGD(kTag, "Zigbee white value=%u", static_cast<unsigned>(s_white));
            changed = true;
        }

        if (changed)
        {
            const esp_err_t err = applyCurrentColor();
            if (err != ESP_OK)
            {
                ESP_LOGE(kTag, "Failed to apply Zigbee color change: %s", esp_err_to_name(err));
                message->out.result = EZB_ZCL_STATUS_FAIL;
            }
        }

        if (s_led != nullptr)
        {
            const RgbwColor &output = s_led->color();
            ESP_LOGD(kTag,
                     "Zigbee state: power=%u level=%u white=%u hue=%u saturation=%u x=%u y=%u "
                     "rgbw=(%u,%u,%u,%u) result=%u",
                     s_power_on ? 1U : 0U,
                     static_cast<unsigned>(s_level),
                     static_cast<unsigned>(s_white),
                     static_cast<unsigned>(s_hue),
                     static_cast<unsigned>(s_saturation),
                     static_cast<unsigned>(s_x),
                     static_cast<unsigned>(s_y),
                     static_cast<unsigned>(output.red),
                     static_cast<unsigned>(output.green),
                     static_cast<unsigned>(output.blue),
                     static_cast<unsigned>(output.white),
                     static_cast<unsigned>(message->out.result));
        }
        else
        {
            ESP_LOGD(kTag,
                     "Zigbee state: power=%u level=%u white=%u hue=%u saturation=%u x=%u y=%u result=%u",
                     s_power_on ? 1U : 0U,
                     static_cast<unsigned>(s_level),
                     static_cast<unsigned>(s_white),
                     static_cast<unsigned>(s_hue),
                     static_cast<unsigned>(s_saturation),
                     static_cast<unsigned>(s_x),
                     static_cast<unsigned>(s_y),
                     static_cast<unsigned>(message->out.result));
        }
    }

    void handleColorModeChange(ezb_zcl_color_control_color_mode_change_message_t *message)
    {
        if (message == nullptr)
        {
            ESP_LOGE(kTag, "Received an empty Zigbee color mode message");
            return;
        }

        message->out.result = EZB_ZCL_STATUS_SUCCESS;
        if (message->info.dst_ep != kLightEndpoint ||
            message->info.cluster_id != EZB_ZCL_CLUSTER_ID_COLOR_CONTROL)
        {
            return;
        }

        ESP_LOGD(kTag, "Color mode change: old=%u new=%u",
                 static_cast<unsigned>(message->in.old_mode),
                 static_cast<unsigned>(message->in.new_mode));
        message->out.color.mode = message->in.new_mode;
        switch (message->in.new_mode)
        {
        case EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_HUE_AND_CURRENT_SATURATION:
        {
            ezb_zcl_attr_desc_t hue_attr =
                ezb_zcl_cluster_get_attr_desc(
                    s_color_control_cluster,
                    EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID,
                    EZB_ZCL_STD_MANUF_CODE);
            ezb_zcl_attr_desc_t saturation_attr =
                ezb_zcl_cluster_get_attr_desc(
                    s_color_control_cluster,
                    EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID,
                    EZB_ZCL_STD_MANUF_CODE);
            if (hue_attr == EZB_INVALID_ZCL_ATTR_DESC ||
                saturation_attr == EZB_INVALID_ZCL_ATTR_DESC)
            {
                ESP_LOGE(kTag, "Hue/saturation attributes are unavailable during mode change");
                message->out.result = EZB_ZCL_STATUS_FAIL;
                return;
            }

            uint8_t current_hue = 0;
            uint8_t current_saturation = 0;
            ezb_err_t zigbee_err = ezb_zcl_attr_desc_get_value(hue_attr, &current_hue);
            if (zigbee_err == EZB_ERR_NONE)
            {
                zigbee_err = ezb_zcl_attr_desc_get_value(saturation_attr, &current_saturation);
            }
            if (zigbee_err != EZB_ERR_NONE)
            {
                ESP_LOGE(kTag, "Failed to read hue/saturation during mode change: %s",
                         esp_err_to_name(esp_zigbee_err_to_esp(zigbee_err)));
                message->out.result = EZB_ZCL_STATUS_FAIL;
                return;
            }
            if (current_hue > 254 || current_saturation > 254)
            {
                ESP_LOGE(kTag, "Invalid hue/saturation attributes during mode change: hue=%u saturation=%u",
                         static_cast<unsigned>(current_hue),
                         static_cast<unsigned>(current_saturation));
                message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                return;
            }

            s_hue = current_hue;
            s_saturation = current_saturation;
            message->out.color.hue = s_hue;
            message->out.color.saturation = s_saturation;
            s_use_hue_saturation = true;
            s_use_color_temperature = false;
            ESP_LOGD(kTag, "Using hue=%u saturation=%u",
                     static_cast<unsigned>(s_hue),
                     static_cast<unsigned>(s_saturation));
            break;
        }
        case EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_X_AND_CURRENT_Y:
            message->out.color.x = s_x;
            message->out.color.y = s_y;
            s_use_hue_saturation = false;
            s_use_color_temperature = false;
            break;
        case EZB_ZCL_COLOR_CONTROL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS:
        {
            ezb_zcl_attr_desc_t color_temperature_attr =
                ezb_zcl_cluster_get_attr_desc(
                    s_color_control_cluster,
                    EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_MIREDS_ID,
                    EZB_ZCL_STD_MANUF_CODE);
            if (color_temperature_attr == EZB_INVALID_ZCL_ATTR_DESC)
            {
                ESP_LOGE(kTag, "Color temperature attribute is unavailable during mode change");
                message->out.result = EZB_ZCL_STATUS_FAIL;
                return;
            }
            uint16_t current_mireds = 0;
            const ezb_err_t zigbee_err =
                ezb_zcl_attr_desc_get_value(color_temperature_attr, &current_mireds);
            if (zigbee_err != EZB_ERR_NONE)
            {
                ESP_LOGE(kTag, "Failed to read color temperature during mode change: %s",
                         esp_err_to_name(esp_zigbee_err_to_esp(zigbee_err)));
                message->out.result = EZB_ZCL_STATUS_FAIL;
                return;
            }
            if (current_mireds < kMinColorTemperatureMireds ||
                current_mireds > kMaxColorTemperatureMireds)
            {
                message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                return;
            }
            s_color_temperature_mireds = current_mireds;
            message->out.color.color_temperature = s_color_temperature_mireds;
            s_use_hue_saturation = false;
            s_use_color_temperature = true;
            break;
        }
        default:
            message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
            return;
        }

        const esp_err_t err = applyCurrentColor();
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to apply Zigbee color mode change: %s", esp_err_to_name(err));
            message->out.result = EZB_ZCL_STATUS_FAIL;
        }
    }

    void actionHandler(ezb_zcl_core_action_callback_id_t callback_id, void *message)
    {
        ESP_LOGD(kTag, "Zigbee action callback: id=%u message=%p",
                 static_cast<unsigned>(callback_id), message);
        if (callback_id == EZB_ZCL_CORE_SET_ATTR_VALUE_CB_ID)
        {
            handleAttribute(static_cast<ezb_zcl_set_attr_value_message_t *>(message));
        }
        else if (callback_id == EZB_ZCL_CORE_COLOR_CONTROL_COLOR_MODE_CHANGE_CB_ID)
        {
            handleColorModeChange(static_cast<ezb_zcl_color_control_color_mode_change_message_t *>(message));
        }
        else if (callback_id == EZB_ZCL_CORE_OTA_UPGRADE_CLIENT_PROGRESS_CB_ID)
        {
            zigbee_ota_handle_progress(static_cast<ezb_zcl_ota_upgrade_client_progress_message_t *>(message));
        }
        else if (callback_id == EZB_ZCL_CORE_OTA_UPGRADE_QUERY_NEXT_IMAGE_RSP_CB_ID)
        {
            zigbee_ota_handle_query(static_cast<ezb_zcl_ota_upgrade_query_next_image_rsp_message_t *>(message));
        }
    }

    void startCommissioning(ezb_bdb_comm_mode_mask_t mode_mask)
    {
        const ezb_err_t zigbee_err = ezb_bdb_start_top_level_commissioning(mode_mask);
        if (zigbee_err != EZB_ERR_NONE)
        {
            const esp_err_t err = esp_zigbee_err_to_esp(zigbee_err);
            ESP_LOGE(kTag, "Failed to start commissioning: %s", esp_err_to_name(err));
        }
    }

    void commissioningRetryTask(void *)
    {
        startCommissioning(EZB_BDB_MODE_NETWORK_STEERING);
    }

    bool appSignalHandler(const ezb_app_signal_t *signal);

    void commissioningRetryTimer(void *)
    {
        const esp_err_t err = esp_zigbee_task_queue_post(commissioningRetryTask, nullptr);
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to queue network steering retry: %s", esp_err_to_name(err));
        }
    }

    void scheduleCommissioningRetry()
    {
        if (!esp_timer_is_active(s_steering_retry_timer))
        {
            const esp_err_t err = esp_timer_start_once(s_steering_retry_timer, kSteeringRetryDelayUs);
            if (err != ESP_OK)
            {
                ESP_LOGE(kTag, "Failed to schedule network steering retry: %s", esp_err_to_name(err));
            }
        }
    }

    esp_err_t createDeviceEndpoints()
    {
        ezb_af_device_desc_t device = ezb_af_create_device_desc();
        ESP_RETURN_ON_FALSE(device != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create Zigbee device descriptor");

        ezb_zha_color_dimmable_light_config_t light_config = EZB_ZHA_COLOR_DIMMABLE_LIGHT_CONFIG();
        light_config.basic_cfg.power_source = EZB_ZCL_BASIC_POWER_SOURCE_SINGLE_PHASE_MAINS;
        light_config.on_off_cfg.on_off = s_power_on;
        light_config.level_cfg.current_level = s_level;
        light_config.color_cfg.current_x = s_x;
        light_config.color_cfg.current_y = s_y;
        light_config.color_cfg.color_mode = EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_X_AND_CURRENT_Y;
        light_config.color_cfg.enhanced_color_mode = EZB_ZCL_COLOR_CONTROL_ENHANCED_COLOR_MODE_CURRENT_X_AND_CURRENT_Y;
        light_config.color_cfg.color_capabilities =
            EZB_ZCL_COLOR_CONTROL_COLOR_CAPABILITIES_HUE_SATURATION_SUPPORTED |
            EZB_ZCL_COLOR_CONTROL_COLOR_CAPABILITIES_XY_SUPPORTED |
            EZB_ZCL_COLOR_CONTROL_COLOR_CAPABILITIES_COLOR_TEMPERATURE_SUPPORTED;

        ezb_af_ep_desc_t light_endpoint = ezb_zha_create_color_dimmable_light(kLightEndpoint, &light_config);
        ESP_RETURN_ON_FALSE(light_endpoint != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create light endpoint");
        ESP_RETURN_ON_ERROR(zigbee_ota_add_cluster(light_endpoint), kTag, "Failed to add OTA client");
        ezb_err_t zigbee_err;
        ezb_zcl_cluster_desc_t on_off_cluster =
            ezb_af_endpoint_get_cluster_desc(light_endpoint, EZB_ZCL_CLUSTER_ID_ON_OFF, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(on_off_cluster != nullptr, ESP_ERR_INVALID_STATE, kTag,
                            "Failed to find light endpoint On/Off cluster");
        zigbee_err = setOnOffAttribute(
            on_off_cluster, EZB_ZCL_ATTR_ON_OFF_START_UP_ON_OFF_ID, &s_startup_on_off);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller startup On/Off");

        ezb_zcl_cluster_desc_t color_control_cluster =
            ezb_af_endpoint_get_cluster_desc(light_endpoint, EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(color_control_cluster != nullptr, ESP_ERR_INVALID_STATE, kTag,
                            "Failed to find light endpoint Color Control cluster");
        s_color_control_cluster = color_control_cluster;
        zigbee_err = setColorControlAttribute(
            color_control_cluster, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID, &s_hue);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller current hue");
        zigbee_err = setColorControlAttribute(
            color_control_cluster, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID, &s_saturation);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller current saturation");
        zigbee_err = setColorControlAttribute(
            color_control_cluster, EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_MIREDS_ID,
            &s_color_temperature_mireds);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller color temperature");
        zigbee_err = setColorControlAttribute(
            color_control_cluster, EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMP_PHYSICAL_MIN_MIREDS_ID,
            &kMinColorTemperatureMireds);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller minimum color temperature");
        zigbee_err = setColorControlAttribute(
            color_control_cluster, EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMP_PHYSICAL_MAX_MIREDS_ID,
            &kMaxColorTemperatureMireds);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag,
                            "Failed to initialize RGBW Controller maximum color temperature");
        ezb_zcl_cluster_desc_t basic_cluster =
            ezb_af_endpoint_get_cluster_desc(light_endpoint, EZB_ZCL_CLUSTER_ID_BASIC, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(basic_cluster != nullptr, ESP_ERR_INVALID_STATE, kTag,
                            "Failed to find light endpoint Basic cluster");
        uint8_t chip_id[6];
        ESP_RETURN_ON_ERROR(esp_efuse_mac_get_default(chip_id), kTag, "Failed to read chip ID");
        constexpr char kHexDigits[] = "0123456789ABCDEF";
        for (uint8_t i = 0; i < sizeof(chip_id); ++i)
        {
            s_serial_number[1 + i * 2] = kHexDigits[chip_id[i] >> 4];
            s_serial_number[2 + i * 2] = kHexDigits[chip_id[i] & 0x0F];
        }
        zigbee_err = ezb_zcl_basic_cluster_desc_add_attr(basic_cluster, EZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, kManufacturerName);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW Controller manufacturer name");
        zigbee_err = ezb_zcl_basic_cluster_desc_add_attr(basic_cluster, EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, kModelIdentifier);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW Controller model identifier");
        zigbee_err = ezb_zcl_basic_cluster_desc_add_attr(basic_cluster, EZB_ZCL_ATTR_BASIC_SERIAL_NUMBER_ID, s_serial_number);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW Controller serial number");
        zigbee_err = ezb_zcl_basic_cluster_desc_add_attr(basic_cluster, EZB_ZCL_ATTR_BASIC_PRODUCT_LABEL_ID, kDefaultName);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW Controller product label");
        zigbee_err = ezb_zcl_basic_cluster_desc_add_attr(basic_cluster, EZB_ZCL_ATTR_BASIC_SW_BUILD_ID_ID, kSoftwareBuildId.data());
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add firmware version");
        zigbee_err = ezb_af_device_add_endpoint_desc(device, light_endpoint);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add light endpoint");

        ezb_af_ep_config_t custom_endpoint_config{};
        custom_endpoint_config.ep_id = kRgbwExtensionEndpoint;
        custom_endpoint_config.app_profile_id = EZB_AF_HA_PROFILE_ID;
        custom_endpoint_config.app_device_id = kCustomDeviceId;
        ezb_af_ep_desc_t custom_endpoint = ezb_af_create_endpoint_desc(&custom_endpoint_config);
        ESP_RETURN_ON_FALSE(custom_endpoint != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create RGBW endpoint");

        const ezb_zcl_custom_cluster_config_t custom_cluster_config{
            kRgbwClusterId,
            nullptr,
            nullptr,
        };
        ezb_zcl_cluster_desc_t custom_cluster =
            ezb_zcl_custom_create_cluster_desc(&custom_cluster_config, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(custom_cluster != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create RGBW cluster");

        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            custom_cluster, kWhiteLevelAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_WRITE, &s_white);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW white attribute");

        zigbee_err = ezb_af_endpoint_add_cluster_desc(custom_endpoint, custom_cluster);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW cluster");

        zigbee_err = ezb_af_device_add_endpoint_desc(device, custom_endpoint);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add RGBW endpoint");

        return esp_zigbee_err_to_esp(ezb_af_device_desc_register(device));
    }

    void zigbeeTask(void *)
    {
        esp_log_level_set(kTag, ESP_LOG_DEBUG);
        esp_zigbee_config_t config{};
        config.device_config.device_type = EZB_NWK_DEVICE_TYPE_ROUTER;
        config.device_config.install_code_policy = false;
        config.device_config.zczr_config.max_children = kMaxChildren;
        config.platform_config.storage_partition_name = "zb_storage";
        config.platform_config.radio_config.radio_mode = ESP_ZIGBEE_RADIO_MODE_NATIVE;
        ESP_ERROR_CHECK(esp_zigbee_init(&config));

        ESP_ERROR_CHECK(createDeviceEndpoints());
        ezb_zcl_core_action_handler_register(actionHandler);
        ESP_ERROR_CHECK(esp_zigbee_err_to_esp(ezb_app_signal_add_handler(appSignalHandler)));
        ESP_ERROR_CHECK(esp_zigbee_err_to_esp(ezb_bdb_set_primary_channel_set(kAllZigbeeChannels)));
        ezb_nwk_set_min_join_lqi(kMinimumJoinLqi);
        ESP_ERROR_CHECK(esp_zigbee_start(false));
        ESP_ERROR_CHECK(esp_zigbee_launch_mainloop());
        vTaskDelete(nullptr);
    }

    bool appSignalHandler(const ezb_app_signal_t *signal)
    {
        if (signal == nullptr || *signal == nullptr)
        {
            ESP_LOGE(kTag, "Received an empty Zigbee application signal");
            return false;
        }

        const ezb_app_signal_type_t type = ezb_app_signal_get_type(signal);
        switch (type)
        {
        case EZB_ZDO_SIGNAL_SKIP_STARTUP:
            startCommissioning(EZB_BDB_MODE_INITIALIZATION);
            return true;
        case EZB_BDB_SIGNAL_DEVICE_FIRST_START:
        case EZB_BDB_SIGNAL_DEVICE_REBOOT:
        {
            const auto *params = static_cast<const ezb_bdb_signal_simple_params_t *>(
                ezb_app_signal_get_params(signal));
            if (params == nullptr)
            {
                ESP_LOGE(kTag, "Zigbee startup signal has no status");
                ota_boot_check_failed();
                return true;
            }
            if (params->status == EZB_BDB_STATUS_SUCCESS)
            {
                ota_boot_check_zigbee_ready();
                if (ezb_bdb_is_factory_new())
                {
                    startCommissioning(EZB_BDB_MODE_NETWORK_STEERING);
                }
            }
            else
            {
                ESP_LOGE(kTag, "Zigbee startup failed with status %u", params->status);
                ota_boot_check_failed();
            }
            return true;
        }
        case EZB_BDB_SIGNAL_STEERING:
        {
            const auto *params =
                static_cast<const ezb_bdb_signal_simple_params_t *>(
                    ezb_app_signal_get_params(signal));

            if (params == nullptr)
            {
                ESP_LOGE(kTag, "Steering signal has no parameters");
                return true;
            }

            switch (params->status)
            {
            case EZB_BDB_STATUS_SUCCESS:
                ESP_LOGI(kTag, "Successfully joined Zigbee network");
                break;

            case EZB_BDB_STATUS_NO_NETWORK:
                ESP_LOGW(kTag,
                         "No Zigbee network found. Check coordinator and permit-join.");
                scheduleCommissioningRetry();
                break;

            case EZB_BDB_STATUS_TCLK_EX_FAILURE:
                ESP_LOGE(kTag, "Trust Center link key exchange failed");
                scheduleCommissioningRetry();
                break;

            default:
                ESP_LOGW(kTag, "Steering failed with BDB status %u",
                         params->status);
                scheduleCommissioningRetry();
                break;
            }

            return true;
        }
        default:
            ESP_LOGD(kTag, "Unhandled Zigbee signal: %s", ezb_app_signal_to_string(type));
            return false;
        }
    }

} // namespace

esp_err_t zigbee_app_start(RgbwLed &led)
{
    s_led = &led;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_RETURN_ON_FALSE(!ota_boot_check_is_trial_boot(), err, kTag,
                            "Refusing to erase NVS during OTA verification");
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), kTag, "Failed to erase NVS");
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, kTag, "Failed to initialize NVS");

    ESP_RETURN_ON_ERROR(loadStartupState(), kTag, "Failed to restore Zigbee startup state");
    ESP_RETURN_ON_ERROR(applyCurrentColor(), kTag, "Failed to apply restored Zigbee power state");

    ESP_RETURN_ON_ERROR(nvs_flash_init_partition("zb_storage"), kTag,
                        "Failed to initialize Zigbee NVS partition");

    const esp_timer_create_args_t retry_timer_args{
        .callback = commissioningRetryTimer,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "zigbee_steering_retry",
        .skip_unhandled_events = true,
    };
    ESP_RETURN_ON_ERROR(esp_timer_create(&retry_timer_args, &s_steering_retry_timer), kTag,
                        "Failed to create commissioning retry timer");

    const BaseType_t result = xTaskCreate(zigbeeTask, "zigbee_main", 6144, nullptr, 5, nullptr);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
