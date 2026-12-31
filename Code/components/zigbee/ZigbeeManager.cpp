#include "ZigbeeManager.h"

#include <cstdint>

#include "LightingTask.h"
#include "EffectsAttributeWriter.h"
#include "SceneCodec.h"
#include "StateStorage.h"
#include "ZigbeeClusters.h"
#include "rgbw_color_math.hpp"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_zigbee.h"
#include "ota_boot_check.hpp"
#include "zigbee_firmware_version.hpp"
#include "zigbee_ota.hpp"
#include "ezbee/aps.h"
#include "ezbee/zha.h"
#include "ezbee/zcl/zcl_reporting.h"
#include "ezbee/zdo/zdo_dev_srv_disc.h"

namespace
{

    constexpr char kTag[] = "zigbee-rgbw";
    constexpr uint8_t kLightEndpoint = 10;
    constexpr uint8_t kMaxChildren = 10;
    constexpr uint8_t kDefaultLevel = 254;
    constexpr uint16_t kDefaultX = 0x616B;
    constexpr uint16_t kDefaultY = 0x607D;
    constexpr uint16_t kDefaultColorTemperatureMireds = 250;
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
    constexpr auto kSoftwareBuildId = zigbeeFirmwareVersion(RGBW_VERSION_STRING);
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
    constexpr uint64_t kLeaveRestartDelayUs = 1000000;

    bool s_power_on = false;
    uint8_t s_startup_on_off = EZB_ZCL_ON_OFF_START_UP_ON_OFF_SET_PREVIOUS_ON_OFF;
    bool s_use_hue_saturation = false;
    bool s_use_color_temperature = false;
    uint8_t s_level = kDefaultLevel;
    uint8_t s_hue = 0;
    uint8_t s_saturation = 0;
    uint16_t s_x = kDefaultX;
    uint16_t s_y = kDefaultY;
    uint16_t s_color_temperature_mireds = kDefaultColorTemperatureMireds;
    uint8_t s_effect = 0;
    uint8_t s_effect_speed = 128;
    uint8_t s_effect_restart = 0;
    uint8_t s_color_order = static_cast<uint8_t>(ColorOrder::Grbw);
    uint8_t s_white_temperature = static_cast<uint8_t>(WhiteTemperature::Warm);
    uint8_t s_button1_event = 0;
    uint8_t s_button2_event = 0;
    ezb_zcl_cluster_desc_t s_color_control_cluster = nullptr;
    EffectsAttributeWriter s_effects_writer(kLightEndpoint);
    esp_timer_handle_t s_steering_retry_timer = nullptr;
    esp_timer_handle_t s_leave_restart_timer = nullptr;
    bool s_local_leave_pending = false;
    bool s_scene_update = false;
    const LightingState *s_scene_target = nullptr;

    const char *effectName(uint8_t effect)
    {
        switch (static_cast<LightingEffect>(effect))
        {
        case LightingEffect::Static:
            return "static";
        case LightingEffect::Rainbow:
            return "rainbow";
        case LightingEffect::Breathing:
            return "breathing";
        case LightingEffect::Fire:
            return "fire";
        case LightingEffect::Sunrise:
            return "sunrise";
        case LightingEffect::Sunset:
            return "sunset";
        case LightingEffect::SunCycle:
            return "sun_cycle";
        }
        return "unknown";
    }

    esp_err_t stopEffect()
    {
        if (s_effect == 0)
            return ESP_OK;
        uint8_t effect = 0;
        const ezb_zcl_status_t status = s_effects_writer.set(kEffectAttributeId, &effect);
        if (status != EZB_ZCL_STATUS_SUCCESS)
        {
            ESP_LOGE(kTag, "Failed to reset effect attribute: ZCL status=0x%02x", static_cast<unsigned>(status));
            return ESP_FAIL;
        }
        ESP_LOGI(kTag, "Color change stopped effect %s (%u)",
                 effectName(s_effect), static_cast<unsigned>(s_effect));
        s_effect = effect;
        const ezb_err_t report_err = s_effects_writer.reportEffect();
        if (report_err != EZB_ERR_NONE)
        {
            ezb_aps_bind_table_iterator_t iterator;
            ezb_aps_bind_table_iterator_init(&iterator);
            ezb_aps_bind_info_t binding{};
            unsigned binding_count = 0;
            ezb_err_t iteration_err;
            while ((iteration_err = ezb_aps_get_next_binding(&iterator, &binding)) == EZB_ERR_NONE)
            {
                if (binding.src_ep == kLightEndpoint && binding.cluster_id == kEffectsClusterId)
                    ++binding_count;
            }
            const bool reporting_info_present = ezb_zcl_reporting_info_find(
                                                    kLightEndpoint, kEffectsClusterId, EZB_ZCL_CLUSTER_SERVER,
                                                    kEffectAttributeId, EZB_ZCL_STD_MANUF_CODE) != EZB_ZCL_INVALID_REPORTING_INFO;
            ESP_LOGE(kTag, "Failed to report static effect: %s (Zigbee error=%d, bindings=%u, reporting_info=%s)",
                     esp_err_to_name(esp_zigbee_err_to_esp(report_err)), report_err, binding_count,
                     reporting_info_present ? "present" : "missing");
            if (iteration_err != EZB_ERR_NOT_FOUND)
                ESP_LOGE(kTag, "Failed to inspect Zigbee bindings: Zigbee error=%d", iteration_err);
        }
        return ESP_OK;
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

    LightingState currentLightingState()
    {
        LightingState state{};
        state.on = s_power_on;
        state.level = s_level;
        state.hue = s_hue;
        state.saturation = s_saturation;
        state.x = s_x;
        state.y = s_y;
        state.temperature = s_color_temperature_mireds;
        state.white_temperature = static_cast<WhiteTemperature>(s_white_temperature);
        state.color_mode = s_use_color_temperature ? LightingColorMode::Temperature
                           : s_use_hue_saturation  ? LightingColorMode::HueSaturation
                                                   : LightingColorMode::Xy;
        state.effect = static_cast<LightingEffect>(s_effect);
        state.speed = s_effect_speed;
        state.effect_restart = s_effect_restart;
        state.color_order = static_cast<ColorOrder>(s_color_order);
        return state;
    }

    esp_err_t applyCurrentColor()
    {
        return lightingTaskSetState(currentLightingState());
    }

    ezb_zcl_status_t checkEffectValue(uint16_t attribute, uint8_t endpoint, void *value)
    {
        if (endpoint != kLightEndpoint || value == nullptr)
        {
            ESP_LOGW(kTag, "Effects write rejected: endpoint=%u attribute=0x%04x value=%s",
                     static_cast<unsigned>(endpoint), static_cast<unsigned>(attribute),
                     value == nullptr ? "null" : "present");
            return EZB_ZCL_STATUS_INVALID_VALUE;
        }
        const uint8_t requested = *static_cast<const uint8_t *>(value);
        if (attribute == kEffectAttributeId)
        {
            if (requested <= static_cast<uint8_t>(LightingEffect::SunCycle))
                return EZB_ZCL_STATUS_SUCCESS;
            ESP_LOGW(kTag, "Effects write rejected: invalid effect=%u", static_cast<unsigned>(requested));
            return EZB_ZCL_STATUS_INVALID_VALUE;
        }
        if (attribute == kEffectSpeedAttributeId)
        {
            if (requested != 0)
                return EZB_ZCL_STATUS_SUCCESS;
            ESP_LOGW(kTag, "Effects write rejected: invalid speed=%u", static_cast<unsigned>(requested));
            return EZB_ZCL_STATUS_INVALID_VALUE;
        }
        ESP_LOGW(kTag, "Effects write rejected: unsupported attribute=0x%04x",
                 static_cast<unsigned>(attribute));
        return EZB_ZCL_STATUS_UNSUP_ATTRIB;
    }

    void effectAttributeWritten(uint8_t endpoint, uint16_t attribute, void *value, uint16_t manufacturer_code)
    {
        if (endpoint != kLightEndpoint || value == nullptr)
        {
            ESP_LOGE(kTag, "Invalid effects attribute notification");
            return;
        }
        if (s_effects_writer.isUpdating())
        {
            ESP_LOGD(kTag, "Effects cluster internal update: attribute=0x%04x",
                     static_cast<unsigned>(attribute));
            return;
        }
        if (attribute == kEffectAttributeId)
        {
            const uint8_t previous = s_effect;
            s_effect = *static_cast<const uint8_t *>(value);
            ESP_LOGI(kTag, "Effects cluster endpoint=%u effect=%s (%u), previous=%s (%u), manufacturer=0x%04x",
                     static_cast<unsigned>(endpoint), effectName(s_effect), static_cast<unsigned>(s_effect),
                     effectName(previous), static_cast<unsigned>(previous), static_cast<unsigned>(manufacturer_code));
        }
        else if (attribute == kEffectSpeedAttributeId)
        {
            const uint8_t previous = s_effect_speed;
            s_effect_speed = *static_cast<const uint8_t *>(value);
            ESP_LOGI(kTag, "Effects cluster endpoint=%u speed=%u, previous=%u, manufacturer=0x%04x",
                     static_cast<unsigned>(endpoint), static_cast<unsigned>(s_effect_speed),
                     static_cast<unsigned>(previous), static_cast<unsigned>(manufacturer_code));
        }
        else
        {
            ESP_LOGE(kTag, "Unexpected effects attribute 0x%04x", attribute);
            return;
        }
        const esp_err_t err = applyCurrentColor();
        if (err != ESP_OK)
            ESP_LOGE(kTag, "Failed to queue effects change: %s", esp_err_to_name(err));
        else
            ESP_LOGD(kTag, "Effects state queued: effect=%s (%u) speed=%u",
                     effectName(s_effect), static_cast<unsigned>(s_effect), static_cast<unsigned>(s_effect_speed));
    }

    ezb_zcl_status_t processEffectsCommand(const ezb_zcl_cmd_hdr_t *header, const uint8_t *, uint16_t payload_length)
    {
        if (header == nullptr || header->dst_ep != kLightEndpoint || header->cmd_id != kRestartEffectCommandId)
        {
            ESP_LOGW(kTag, "Unsupported effects command");
            return EZB_ZCL_STATUS_UNSUP_CMD;
        }
        if (payload_length != 0)
        {
            ESP_LOGW(kTag, "Effect restart rejected: unexpected payload length=%u",
                     static_cast<unsigned>(payload_length));
            return EZB_ZCL_STATUS_MALFORMED_CMD;
        }
        ++s_effect_restart;
        const esp_err_t err = applyCurrentColor();
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to queue effect restart: %s", esp_err_to_name(err));
            return EZB_ZCL_STATUS_FAIL;
        }
        ESP_LOGI(kTag, "Restarting effect %s (%u)", effectName(s_effect), static_cast<unsigned>(s_effect));
        return EZB_ZCL_STATUS_SUCCESS;
    }

    void effectsClusterInit(uint8_t endpoint)
    {
        ezb_zcl_custom_cluster_handlers_t handlers{};
        handlers.cluster_id = kEffectsClusterId;
        handlers.cluster_role = EZB_ZCL_CLUSTER_SERVER;
        handlers.check_value_cb = checkEffectValue;
        handlers.write_attr_cb = effectAttributeWritten;
        handlers.process_cmd_cb = processEffectsCommand;
        ESP_ERROR_CHECK(esp_zigbee_err_to_esp(ezb_zcl_custom_cluster_handlers_register(&handlers)));
        ESP_LOGI(kTag, "Effects cluster 0x%04x initialized on endpoint %u: effect=%s (%u), speed=%u",
                 static_cast<unsigned>(kEffectsClusterId), static_cast<unsigned>(endpoint),
                 effectName(s_effect), static_cast<unsigned>(s_effect), static_cast<unsigned>(s_effect_speed));
    }

    ezb_zcl_status_t checkColorOrderValue(uint16_t attribute, uint8_t endpoint, void *value)
    {
        if (endpoint != kLightEndpoint || value == nullptr)
            return EZB_ZCL_STATUS_INVALID_VALUE;
        const uint8_t requested = *static_cast<const uint8_t *>(value);
        if (attribute == kWhiteTemperatureAttributeId)
        {
            if (!validWhiteTemperature(requested))
            {
                ESP_LOGW(kTag, "Invalid white LED temperature preset: %u", static_cast<unsigned>(requested));
                return EZB_ZCL_STATUS_INVALID_VALUE;
            }
            if (requested != s_white_temperature)
            {
                const esp_err_t err = saveWhiteTemperature(requested);
                if (err != ESP_OK)
                {
                    ESP_LOGE(kTag, "Failed to save white LED temperature preset: %s", esp_err_to_name(err));
                    return EZB_ZCL_STATUS_FAIL;
                }
            }
            return EZB_ZCL_STATUS_SUCCESS;
        }
        if (attribute != kColorOrderAttributeId)
            return EZB_ZCL_STATUS_UNSUP_ATTRIB;
        if (!validColorOrder(requested))
        {
            ESP_LOGW(kTag, "Invalid color order: %u", static_cast<unsigned>(requested));
            return EZB_ZCL_STATUS_INVALID_VALUE;
        }
        if (requested != s_color_order)
        {
            const esp_err_t err = saveColorOrder(requested);
            if (err != ESP_OK)
            {
                ESP_LOGE(kTag, "Failed to save color order: %s", esp_err_to_name(err));
                return EZB_ZCL_STATUS_FAIL;
            }
        }
        return EZB_ZCL_STATUS_SUCCESS;
    }

    void colorOrderAttributeWritten(uint8_t endpoint, uint16_t attribute, void *value, uint16_t)
    {
        if (endpoint != kLightEndpoint || value == nullptr)
        {
            ESP_LOGE(kTag, "Invalid color configuration attribute notification");
            return;
        }
        const uint8_t requested = *static_cast<const uint8_t *>(value);
        if (attribute == kWhiteTemperatureAttributeId && validWhiteTemperature(requested))
        {
            s_white_temperature = requested;
            ESP_LOGI(kTag, "White LED temperature preset=%u (%u mireds)",
                     static_cast<unsigned>(requested),
                     static_cast<unsigned>(whiteTemperatureMireds(static_cast<WhiteTemperature>(requested))));
        }
        else if (attribute == kColorOrderAttributeId && validColorOrder(requested))
        {
            s_color_order = requested;
            ESP_LOGI(kTag, "Color order set to %s",
                     requested == static_cast<uint8_t>(ColorOrder::Grbw) ? "GRBW" : "RGBW");
        }
        else
        {
            ESP_LOGE(kTag, "Invalid color configuration notification: attribute=0x%04x value=%u",
                     static_cast<unsigned>(attribute), static_cast<unsigned>(requested));
            return;
        }
        const esp_err_t err = applyCurrentColor();
        if (err != ESP_OK)
            ESP_LOGE(kTag, "Failed to queue color configuration change: %s", esp_err_to_name(err));
    }

    void colorOrderClusterInit(uint8_t endpoint)
    {
        ezb_zcl_custom_cluster_handlers_t handlers{};
        handlers.cluster_id = kColorOrderClusterId;
        handlers.cluster_role = EZB_ZCL_CLUSTER_SERVER;
        handlers.check_value_cb = checkColorOrderValue;
        handlers.write_attr_cb = colorOrderAttributeWritten;
        ESP_ERROR_CHECK(esp_zigbee_err_to_esp(ezb_zcl_custom_cluster_handlers_register(&handlers)));
        ESP_LOGI(kTag, "Color-order cluster 0x%04x initialized on endpoint %u",
                 static_cast<unsigned>(kColorOrderClusterId), static_cast<unsigned>(endpoint));
    }

    void buttonEventsClusterInit(uint8_t endpoint)
    {
        ESP_LOGI(kTag, "Button events cluster 0x%04x initialized on endpoint %u",
                 static_cast<unsigned>(kButtonEventsClusterId), static_cast<unsigned>(endpoint));
    }

    void reportButtonEventTask(void *context)
    {
        const uintptr_t payload = reinterpret_cast<uintptr_t>(context);
        const uint8_t button_index = static_cast<uint8_t>(payload >> 8);
        uint8_t event_value = static_cast<uint8_t>(payload);
        if (button_index >= 2 || event_value < 1 || event_value > 3)
        {
            ESP_LOGE(kTag, "Invalid queued button event payload: 0x%lx",
                     static_cast<unsigned long>(payload));
            return;
        }
        const uint16_t attribute = button_index == 0 ? kButton1EventAttributeId : kButton2EventAttributeId;
        const ezb_zcl_status_t status = ezb_zcl_set_attr_value(
            kLightEndpoint, kButtonEventsClusterId, EZB_ZCL_CLUSTER_SERVER, attribute,
            EZB_ZCL_STD_MANUF_CODE, &event_value, false);
        if (status != EZB_ZCL_STATUS_SUCCESS)
        {
            ESP_LOGE(kTag, "Failed to update button %u event attribute: ZCL status=0x%02x",
                     static_cast<unsigned>(button_index + 1), static_cast<unsigned>(status));
            return;
        }

        ezb_zcl_report_attr_cmd_t command{};
        command.cmd_ctrl.dst_addr.addr_mode = EZB_ADDR_MODE_NONE;
        command.cmd_ctrl.src_ep = kLightEndpoint;
        command.cmd_ctrl.cluster_id = kButtonEventsClusterId;
        command.cmd_ctrl.fc.direction = EZB_ZCL_CMD_DIRECTION_TO_CLI;
        command.payload.attr_id = attribute;
        const ezb_err_t err = ezb_zcl_report_attr_cmd_req(&command);
        if (err != EZB_ERR_NONE)
            ESP_LOGE(kTag, "Failed to report button %u event: %d",
                     static_cast<unsigned>(button_index + 1), err);
        else
            ESP_LOGI(kTag, "Reported button %u event=%u",
                     static_cast<unsigned>(button_index + 1), static_cast<unsigned>(event_value));
    }

    esp_err_t loadStartupState()
    {
        esp_err_t err = loadColorOrder(&s_color_order);
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to load color order: %s", esp_err_to_name(err));
            return err;
        }
        ESP_LOGI(kTag, "Restored color order: %s",
                 s_color_order == static_cast<uint8_t>(ColorOrder::Grbw) ? "GRBW" : "RGBW");
        err = loadWhiteTemperature(&s_white_temperature);
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to load white LED temperature preset: %s", esp_err_to_name(err));
            return err;
        }
        ESP_LOGI(kTag, "Restored white LED temperature preset=%u (%u mireds)",
                 static_cast<unsigned>(s_white_temperature),
                 static_cast<unsigned>(whiteTemperatureMireds(static_cast<WhiteTemperature>(s_white_temperature))));
        uint8_t stored_power = 0;
        err = loadNvsByte(kPowerOnNvsKey, &stored_power);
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
        if (s_scene_update)
            return;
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
        bool color_changed = false;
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
                    color_changed = true;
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
                    color_changed = true;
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
                    color_changed = true;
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
                    color_changed = true;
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
                    color_changed = true;
                    s_use_hue_saturation = false;
                    s_use_color_temperature = true;
                    ESP_LOGD(kTag, "Zigbee color temperature value=%u mireds",
                             static_cast<unsigned>(s_color_temperature_mireds));
                    changed = true;
                }
            }
        }
        if (changed)
        {
            esp_err_t err = color_changed ? stopEffect() : ESP_OK;
            if (err == ESP_OK)
                err = applyCurrentColor();
            if (err != ESP_OK)
            {
                ESP_LOGE(kTag, "Failed to apply Zigbee color change: %s", esp_err_to_name(err));
                message->out.result = EZB_ZCL_STATUS_FAIL;
            }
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
        if (s_scene_update)
        {
            message->out.color.mode = message->in.new_mode;
            if (s_scene_target != nullptr)
            {
                if (message->in.new_mode == EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_HUE_AND_CURRENT_SATURATION)
                {
                    message->out.color.hue = s_scene_target->hue;
                    message->out.color.saturation = s_scene_target->saturation;
                }
                else if (message->in.new_mode == EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_X_AND_CURRENT_Y)
                {
                    message->out.color.x = s_scene_target->x;
                    message->out.color.y = s_scene_target->y;
                }
                else if (message->in.new_mode == EZB_ZCL_COLOR_CONTROL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS)
                {
                    message->out.color.color_temperature = s_scene_target->temperature;
                }
            }
            return;
        }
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

        esp_err_t err = stopEffect();
        if (err == ESP_OK)
            err = applyCurrentColor();
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to apply Zigbee color mode change: %s", esp_err_to_name(err));
            message->out.result = EZB_ZCL_STATUS_FAIL;
        }
    }

    void handleStoreScene(ezb_zcl_scenes_store_scene_message_t *message)
    {
        if (message == nullptr)
        {
            ESP_LOGE(kTag, "Received an empty store scene message");
            return;
        }
        if (message->info.status != EZB_ZCL_STATUS_SUCCESS || message->info.dst_ep != kLightEndpoint)
        {
            message->out.result = EZB_ZCL_STATUS_FAIL;
            return;
        }
        const LightingState state = currentLightingState();
        uint8_t on = state.on ? 1 : 0;
        uint8_t level = state.level;
        uint8_t color[4];
        sceneWrite16(color, state.x);
        sceneWrite16(color + 2, state.y);
        uint8_t custom[12];
        sceneEncodePrivate(state, custom);
        ezb_zcl_scenes_extension_field_t effect_field{nullptr, kEffectsClusterId, sizeof(custom), custom};
        ezb_zcl_scenes_extension_field_t color_field{&effect_field, EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, sizeof(color), color};
        ezb_zcl_scenes_extension_field_t level_field{&color_field, EZB_ZCL_CLUSTER_ID_LEVEL, sizeof(level), &level};
        ezb_zcl_scenes_extension_field_t on_field{&level_field, EZB_ZCL_CLUSTER_ID_ON_OFF, sizeof(on), &on};
        const ezb_err_t err = ezb_zcl_scenes_table_store(
            kLightEndpoint, message->in.group_id, message->in.scene_id, 0, &on_field);
        if (err != EZB_ERR_NONE)
        {
            message->out.result = err == EZB_ERR_NO_MEM ? EZB_ZCL_STATUS_INSUFFICIENT_SPACE : EZB_ZCL_STATUS_FAIL;
            ESP_LOGE(kTag, "Failed to store scene: Zigbee error=%d", err);
            return;
        }
        message->out.result = EZB_ZCL_STATUS_SUCCESS;
        ESP_LOGI(kTag, "Stored scene=%u group=0x%04x effect=%u speed=%u",
                 message->in.scene_id, message->in.group_id, static_cast<unsigned>(state.effect), state.speed);
    }

    bool setSceneAttribute(uint16_t cluster, uint16_t attribute, void *value)
    {
        const ezb_zcl_status_t status = ezb_zcl_set_attr_value(
            kLightEndpoint, cluster, EZB_ZCL_CLUSTER_SERVER, attribute, EZB_ZCL_STD_MANUF_CODE, value, false);
        if (status != EZB_ZCL_STATUS_SUCCESS)
            ESP_LOGE(kTag, "Scene attribute update failed: cluster=0x%04x attribute=0x%04x status=0x%02x",
                     cluster, attribute, static_cast<unsigned>(status));
        return status == EZB_ZCL_STATUS_SUCCESS;
    }

    bool syncSceneAttributes(SceneChanges &changes)
    {
        LightingState &state = changes.state;
        uint8_t mode = state.color_mode == LightingColorMode::Temperature
                           ? EZB_ZCL_COLOR_CONTROL_COLOR_MODE_COLOR_TEMPERATURE_MIREDS
                       : state.color_mode == LightingColorMode::HueSaturation
                           ? EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_HUE_AND_CURRENT_SATURATION
                           : EZB_ZCL_COLOR_CONTROL_COLOR_MODE_CURRENT_X_AND_CURRENT_Y;
        uint8_t effect = static_cast<uint8_t>(state.effect);
        s_scene_update = true;
        s_scene_target = &state;
        const bool ok =
            (!changes.on || setSceneAttribute(EZB_ZCL_CLUSTER_ID_ON_OFF, EZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &state.on)) &&
            (!changes.level || setSceneAttribute(EZB_ZCL_CLUSTER_ID_LEVEL, EZB_ZCL_ATTR_LEVEL_CURRENT_LEVEL_ID, &state.level)) &&
            (!changes.color ||
             (setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_X_ID, &state.x) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_Y_ID, &state.y) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_HUE_ID, &state.hue) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_CURRENT_SATURATION_ID, &state.saturation) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_TEMPERATURE_MIREDS_ID, &state.temperature) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_COLOR_MODE_ID, &mode) &&
              setSceneAttribute(EZB_ZCL_CLUSTER_ID_COLOR_CONTROL, EZB_ZCL_ATTR_COLOR_CONTROL_ENHANCED_COLOR_MODE_ID, &mode))) &&
            (!changes.effect ||
             (s_effects_writer.set(kEffectAttributeId, &effect) == EZB_ZCL_STATUS_SUCCESS &&
              s_effects_writer.set(kEffectSpeedAttributeId, &state.speed) == EZB_ZCL_STATUS_SUCCESS));
        s_scene_update = false;
        s_scene_target = nullptr;
        return ok;
    }

    void handleRecallScene(ezb_zcl_scenes_recall_scene_message_t *message)
    {
        if (message == nullptr)
        {
            ESP_LOGE(kTag, "Received an empty recall scene message");
            return;
        }
        if (message->info.status != EZB_ZCL_STATUS_SUCCESS || message->info.dst_ep != kLightEndpoint)
        {
            message->out.result = EZB_ZCL_STATUS_FAIL;
            return;
        }
        SceneChanges changes{currentLightingState()};
        const ezb_zcl_scenes_extension_field_t *private_field = nullptr;
        for (auto *field = message->in.field_set; field != nullptr; field = field->next)
        {
            if (field->cluster_id == kEffectsClusterId)
            {
                if (private_field != nullptr)
                {
                    message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                    ESP_LOGE(kTag, "Duplicate effects field in scene");
                    return;
                }
                private_field = field;
                continue;
            }
            if (!sceneDecodeField(changes, field->cluster_id, field->value, field->length))
            {
                message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
                ESP_LOGE(kTag, "Invalid scene field: cluster=0x%04x length=%u", field->cluster_id, field->length);
                return;
            }
        }
        if (private_field != nullptr &&
            !sceneDecodeField(changes, private_field->cluster_id, private_field->value, private_field->length))
        {
            message->out.result = EZB_ZCL_STATUS_INVALID_VALUE;
            ESP_LOGE(kTag, "Invalid effects field in scene");
            return;
        }
        if (changes.color && !changes.effect)
        {
            changes.state.effect = LightingEffect::Static;
            changes.effect = true;
        }
        SceneChanges previous = changes;
        previous.state = currentLightingState();
        LightingState &state = changes.state;
        uint8_t effect = static_cast<uint8_t>(state.effect);
        const bool power_changed = changes.on && state.on != s_power_on;
        bool power_saved = false;
        esp_err_t err = ESP_OK;
        const bool synced = syncSceneAttributes(changes);
        if (synced && power_changed)
        {
            err = saveNvsByte(kPowerOnNvsKey, state.on ? 1U : 0U);
            power_saved = err == ESP_OK;
        }
        if (synced && err == ESP_OK)
            err = lightingTaskSetSceneState(state, static_cast<uint32_t>(message->in.transition_time) * 100U);
        if (!synced || err != ESP_OK)
        {
            message->out.result = EZB_ZCL_STATUS_FAIL;
            ESP_LOGE(kTag, "Failed to apply scene: attributes=%s error=%s",
                     synced ? "ok" : "failed", esp_err_to_name(err));
            if (!syncSceneAttributes(previous))
                ESP_LOGE(kTag, "Failed to restore previous Zigbee attributes after scene failure");
            if (power_saved && saveNvsByte(kPowerOnNvsKey, previous.state.on ? 1U : 0U) != ESP_OK)
                ESP_LOGE(kTag, "Failed to restore previous saved power state after scene failure");
            return;
        }
        s_power_on = state.on;
        s_level = state.level;
        s_x = state.x;
        s_y = state.y;
        s_hue = state.hue;
        s_saturation = state.saturation;
        s_color_temperature_mireds = state.temperature;
        s_use_hue_saturation = state.color_mode == LightingColorMode::HueSaturation;
        s_use_color_temperature = state.color_mode == LightingColorMode::Temperature;
        s_effect = effect;
        s_effect_speed = state.speed;
        if (changes.effect)
        {
            const ezb_err_t effect_err = s_effects_writer.report(kEffectAttributeId);
            const ezb_err_t speed_err = s_effects_writer.report(kEffectSpeedAttributeId);
            if (effect_err != EZB_ERR_NONE || speed_err != EZB_ERR_NONE)
                ESP_LOGE(kTag, "Failed to report scene effects: effect=%d speed=%d", effect_err, speed_err);
        }
        message->out.result = EZB_ZCL_STATUS_SUCCESS;
        ESP_LOGI(kTag, "Recalled scene=%u group=0x%04x transition=%u effect=%u speed=%u",
                 message->in.scene_id, message->in.group_id, message->in.transition_time, effect, state.speed);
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
        else if (callback_id == EZB_ZCL_CORE_SCENES_STORE_SCENE_CB_ID)
        {
            handleStoreScene(static_cast<ezb_zcl_scenes_store_scene_message_t *>(message));
        }
        else if (callback_id == EZB_ZCL_CORE_SCENES_RECALL_SCENE_CB_ID)
        {
            handleRecallScene(static_cast<ezb_zcl_scenes_recall_scene_message_t *>(message));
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

    void setNetworkIndicator(LightingNetworkIndicator indicator)
    {
        const esp_err_t err = lightingTaskSetNetworkIndicator(indicator);
        if (err != ESP_OK)
            ESP_LOGE(kTag, "Failed to update network indicator: %s", esp_err_to_name(err));
    }

    void startCommissioning(ezb_bdb_comm_mode_mask_t mode_mask)
    {
        if (s_local_leave_pending)
            return;
        const ezb_err_t zigbee_err = ezb_bdb_start_top_level_commissioning(mode_mask);
        if (zigbee_err != EZB_ERR_NONE)
        {
            const esp_err_t err = esp_zigbee_err_to_esp(zigbee_err);
            ESP_LOGE(kTag, "Failed to start commissioning: %s", esp_err_to_name(err));
            if (mode_mask & EZB_BDB_MODE_NETWORK_STEERING)
                setNetworkIndicator(LightingNetworkIndicator::None);
        }
        else if (mode_mask & EZB_BDB_MODE_NETWORK_STEERING)
            setNetworkIndicator(LightingNetworkIndicator::Searching);
    }

    void startupAnnouncementComplete(const ezb_zdo_device_annce_req_result_t *result, void *)
    {
        if (result == nullptr)
        {
            ESP_LOGE(kTag, "Startup device announcement returned no result");
        }
        else if (result->error != EZB_ERR_NONE)
        {
            ESP_LOGE(kTag, "Startup device announcement failed: %d", static_cast<int>(result->error));
        }
        else
        {
            ESP_LOGI(kTag, "Startup device announcement sent");
        }
    }

    void announceStartup()
    {
        static const ezb_zdo_device_annce_req_t request{startupAnnouncementComplete, nullptr};
        const ezb_err_t err = ezb_zdo_device_annce_req(&request);
        if (err != EZB_ERR_NONE)
        {
            ESP_LOGE(kTag, "Failed to request startup device announcement: %d", static_cast<int>(err));
        }
    }

    void commissioningRetryTask(void *)
    {
        if (!ezb_bdb_dev_joined())
            startCommissioning(EZB_BDB_MODE_NETWORK_STEERING);
    }

    void leaveNetworkTask(void *)
    {
        if (s_local_leave_pending)
            return;
        if (!ezb_bdb_dev_joined())
        {
            ESP_LOGI(kTag, "Ignoring network reset: device is not joined");
            return;
        }
        ESP_LOGI(kTag, "Leaving Zigbee network");
        s_local_leave_pending = true;
        ezb_bdb_reset_via_local_action();
    }

    void leaveRestartTimer(void *)
    {
        ESP_LOGI(kTag, "Restarting after Zigbee network reset");
        esp_restart();
    }

    bool appSignalHandler(const ezb_app_signal_t *signal);

    void commissioningRetryTimer(void *)
    {
        const esp_err_t err = esp_zigbee_task_queue_post(commissioningRetryTask, nullptr);
        if (err != ESP_OK)
        {
            ESP_LOGE(kTag, "Failed to queue network steering retry: %s", esp_err_to_name(err));
            setNetworkIndicator(LightingNetworkIndicator::None);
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
                setNetworkIndicator(LightingNetworkIndicator::None);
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
        const ezb_zcl_custom_cluster_config_t effects_config{kEffectsClusterId, effectsClusterInit, nullptr};
        ezb_zcl_cluster_desc_t effects_cluster =
            ezb_zcl_custom_create_cluster_desc(&effects_config, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(effects_cluster != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create effects cluster");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            effects_cluster, kEffectAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_WRITE | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_effect);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add effect attribute");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            effects_cluster, kEffectSpeedAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_WRITE | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_effect_speed);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add effect speed attribute");
        zigbee_err = ezb_af_endpoint_add_cluster_desc(light_endpoint, effects_cluster);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add effects cluster");
        const ezb_zcl_custom_cluster_config_t order_config{kColorOrderClusterId, colorOrderClusterInit, nullptr};
        ezb_zcl_cluster_desc_t order_cluster =
            ezb_zcl_custom_create_cluster_desc(&order_config, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(order_cluster != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create color-order cluster");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            order_cluster, kColorOrderAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_WRITE | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_color_order);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add color-order attribute");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            order_cluster, kWhiteTemperatureAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_WRITE | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_white_temperature);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add white temperature attribute");
        zigbee_err = ezb_af_endpoint_add_cluster_desc(light_endpoint, order_cluster);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add color-order cluster");
        const ezb_zcl_custom_cluster_config_t button_events_config{kButtonEventsClusterId, buttonEventsClusterInit, nullptr};
        ezb_zcl_cluster_desc_t button_events_cluster =
            ezb_zcl_custom_create_cluster_desc(&button_events_config, EZB_ZCL_CLUSTER_SERVER);
        ESP_RETURN_ON_FALSE(button_events_cluster != nullptr, ESP_ERR_NO_MEM, kTag,
                            "Failed to create button events cluster");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            button_events_cluster, kButton1EventAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_ONLY | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_button1_event);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add button 1 event attribute");
        zigbee_err = ezb_zcl_custom_cluster_desc_add_attr(
            button_events_cluster, kButton2EventAttributeId, EZB_ZCL_ATTR_TYPE_UINT8,
            EZB_ZCL_ATTR_ACCESS_READ_ONLY | EZB_ZCL_ATTR_ACCESS_REPORTING, &s_button2_event);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add button 2 event attribute");
        zigbee_err = ezb_af_endpoint_add_cluster_desc(light_endpoint, button_events_cluster);
        ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(zigbee_err), kTag, "Failed to add button events cluster");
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

        return esp_zigbee_err_to_esp(ezb_af_device_desc_register(device));
    }

    void zigbeeTask(void *)
    {
#if CONFIG_LOG_MAXIMUM_LEVEL > 3
        esp_log_level_set(kTag, ESP_LOG_DEBUG);
#endif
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
                else if (type == EZB_BDB_SIGNAL_DEVICE_REBOOT)
                {
                    announceStartup();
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
                setNetworkIndicator(LightingNetworkIndicator::Joined);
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
        case EZB_ZDO_SIGNAL_LEAVE:
        {
            if (!s_local_leave_pending)
                return false;
            const auto *params = static_cast<const ezb_zdo_signal_leave_params_t *>(
                ezb_app_signal_get_params(signal));
            if (params == nullptr || params->leave_type != EZB_ZDO_LEAVE_TYPE_RESET)
            {
                ESP_LOGE(kTag, "Unexpected Zigbee leave signal during network reset");
                return false;
            }
            ESP_LOGI(kTag, "Zigbee network reset complete; restarting in 1 second");
            const esp_err_t err = esp_timer_start_once(s_leave_restart_timer, kLeaveRestartDelayUs);
            if (err != ESP_OK)
                ESP_LOGE(kTag, "Failed to schedule restart after network reset: %s", esp_err_to_name(err));
            return true;
        }
        default:
            ESP_LOGD(kTag, "Unhandled Zigbee signal: %s", ezb_app_signal_to_string(type));
            return false;
        }
    }

} // namespace

esp_err_t zigbee_app_start()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_RETURN_ON_FALSE(!ota_boot_check_is_trial_boot(), err, kTag,
                            "Refusing to erase NVS during OTA verification");
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), kTag, "Failed to erase NVS");
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, kTag, "Failed to initialize NVS");

    ESP_RETURN_ON_ERROR(lightingTaskStart(), kTag, "Failed to start lighting task");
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

    const esp_timer_create_args_t leave_restart_timer_args{
        .callback = leaveRestartTimer,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "zigbee_leave_restart",
        .skip_unhandled_events = true,
    };
    ESP_RETURN_ON_ERROR(esp_timer_create(&leave_restart_timer_args, &s_leave_restart_timer), kTag,
                        "Failed to create network reset restart timer");

    const BaseType_t result = xTaskCreate(zigbeeTask, "zigbee_main", 6144, nullptr, 5, nullptr);
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void zigbee_leave_network()
{
    const esp_err_t err = esp_zigbee_task_queue_post(leaveNetworkTask, nullptr);
    if (err != ESP_OK)
        ESP_LOGE(kTag, "Failed to queue Zigbee network reset: %s", esp_err_to_name(err));
}

void zigbee_report_button_event(uint8_t button_index, ButtonEvent event)
{
    if (button_index >= 2)
    {
        ESP_LOGE(kTag, "Invalid button index for Zigbee event: %u", static_cast<unsigned>(button_index));
        return;
    }

    uint8_t event_value = 0;
    switch (event)
    {
    case ButtonEvent::SinglePress:
        ESP_LOGI(kTag, "Single press detected");
        event_value = 1;
        break;
    case ButtonEvent::DoublePress:
        ESP_LOGI(kTag, "Double press detected");
        event_value = 2;
        break;
    case ButtonEvent::LongPress:
        ESP_LOGI(kTag, "Long press detected");
        event_value = 3;
        break;
    default:
        ESP_LOGE(kTag, "Invalid button event for Zigbee report: %u", static_cast<unsigned>(event));
        return;
    }

    const uintptr_t payload = (static_cast<uintptr_t>(button_index) << 8) | event_value;
    const esp_err_t err = esp_zigbee_task_queue_post(
        reportButtonEventTask, reinterpret_cast<void *>(payload));
    if (err != ESP_OK)
        ESP_LOGE(kTag, "Failed to queue button %u event report: %s",
                 static_cast<unsigned>(button_index + 1), esp_err_to_name(err));
}
