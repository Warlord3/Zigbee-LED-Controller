#pragma once

#include <cstddef>
#include <cstdint>

#include "LightingState.h"
#include "ZigbeeClusters.h"
#include "rgbw_color_math.hpp"

struct SceneChanges
{
    LightingState state;
    bool on = false;
    bool level = false;
    bool color = false;
    bool effect = false;
};

inline uint16_t sceneRead16(const uint8_t *bytes)
{
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

inline void sceneWrite16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = static_cast<uint8_t>(value);
    bytes[1] = static_cast<uint8_t>(value >> 8);
}

inline void sceneEncodePrivate(const LightingState &state, uint8_t (&bytes)[12])
{
    bytes[0] = 1;
    bytes[1] = static_cast<uint8_t>(state.color_mode);
    bytes[2] = state.hue;
    bytes[3] = state.saturation;
    sceneWrite16(bytes + 4, state.x);
    sceneWrite16(bytes + 6, state.y);
    sceneWrite16(bytes + 8, state.temperature);
    bytes[10] = static_cast<uint8_t>(state.effect);
    bytes[11] = state.speed;
}

inline bool sceneDecodeField(SceneChanges &changes, uint16_t cluster, const uint8_t *value, size_t length)
{
    if (cluster != 0x0006 && cluster != 0x0008 && cluster != 0x0300 && cluster != kEffectsClusterId)
        return true;
    if (value == nullptr)
        return false;
    if (cluster == 0x0006)
    {
        if (length != 1 || value[0] > 1)
            return false;
        changes.state.on = value[0] != 0;
        changes.on = true;
    }
    else if (cluster == 0x0008)
    {
        if (length != 1 || value[0] > 254)
            return false;
        changes.state.level = value[0];
        changes.level = true;
    }
    else if (cluster == 0x0300)
    {
        if (length != 4 && length != 13)
            return false;
        const uint16_t x = sceneRead16(value);
        const uint16_t y = sceneRead16(value + 2);
        if (length == 13 && sceneRead16(value + 11) != 0 && sceneRead16(value + 11) != UINT16_MAX)
        {
            const uint16_t temperature = sceneRead16(value + 11);
            if (temperature < kMinColorTemperatureMireds || temperature > kMaxColorTemperatureMireds)
                return false;
            changes.state.temperature = temperature;
            changes.state.color_mode = LightingColorMode::Temperature;
        }
        else if (length == 13 && x == 0 && y == 0)
        {
            if (value[6] > 254)
                return false;
            changes.state.hue = static_cast<uint8_t>((static_cast<uint32_t>(sceneRead16(value + 4)) * 254U + 32767U) / 65535U);
            changes.state.saturation = value[6];
            changes.state.color_mode = LightingColorMode::HueSaturation;
        }
        else
        {
            if (y == 0 || static_cast<uint32_t>(x) + y > UINT16_MAX)
                return false;
            changes.state.x = x;
            changes.state.y = y;
            changes.state.color_mode = LightingColorMode::Xy;
        }
        changes.color = true;
    }
    else
    {
        if (length != 12 || value[0] != 1 || value[1] > 2 || value[2] > 254 ||
            value[3] > 254 || value[10] > static_cast<uint8_t>(LightingEffect::SunCycle) || value[11] == 0)
            return false;
        const uint16_t x = sceneRead16(value + 4);
        const uint16_t y = sceneRead16(value + 6);
        const uint16_t temperature = sceneRead16(value + 8);
        if (y == 0 || static_cast<uint32_t>(x) + y > UINT16_MAX ||
            temperature < kMinColorTemperatureMireds || temperature > kMaxColorTemperatureMireds)
            return false;
        changes.state.color_mode = static_cast<LightingColorMode>(value[1]);
        changes.state.hue = value[2];
        changes.state.saturation = value[3];
        changes.state.x = x;
        changes.state.y = y;
        changes.state.temperature = temperature;
        changes.state.effect = static_cast<LightingEffect>(value[10]);
        changes.state.speed = value[11];
        changes.color = true;
        changes.effect = true;
    }
    return true;
}
