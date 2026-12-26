#pragma once

#include <cmath>
#include <cstdint>

#include "rgbw_led.hpp"
#include "WhiteTemperature.h"

constexpr uint16_t kMinColorTemperatureMireds = 153;
constexpr uint16_t kMaxColorTemperatureMireds = 500;

inline uint8_t rgbwColorComponent(float value)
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

inline RgbwColor rgbwColorFromMireds(uint16_t mireds, uint8_t white)
{
    const float temperature = 10000.0F / static_cast<float>(mireds);
    const float red = temperature <= 66.0F
                          ? 255.0F
                          : 329.698727446F * std::pow(temperature - 60.0F, -0.1332047592F);
    const float green = temperature <= 66.0F
                            ? 99.4708025861F * std::log(temperature) - 161.1195681661F
                            : 288.1221695283F * std::pow(temperature - 60.0F, -0.0755148492F);
    const float blue = temperature >= 66.0F
                           ? 255.0F
                           : temperature <= 19.0F
                                 ? 0.0F
                                 : 138.5177312231F * std::log(temperature - 10.0F) - 305.0447927307F;

    return {rgbwColorComponent(red), rgbwColorComponent(green), rgbwColorComponent(blue), white};
}

inline RgbwColor rgbwTemperatureMix(uint16_t mireds, WhiteTemperature white_temperature)
{
    if (mireds < kMinColorTemperatureMireds)
        mireds = kMinColorTemperatureMireds;
    else if (mireds > kMaxColorTemperatureMireds)
        mireds = kMaxColorTemperatureMireds;

    const uint16_t reference = whiteTemperatureMireds(white_temperature);
    if (mireds <= reference)
    {
        constexpr uint16_t range = kMaxColorTemperatureMireds - kMinColorTemperatureMireds;
        const uint8_t blue = static_cast<uint8_t>(
            (static_cast<uint32_t>(reference - mireds) * 255U + range / 2U) / range);
        return {0, 0, blue, 255};
    }

    const uint16_t range = kMaxColorTemperatureMireds - reference;
    const uint16_t warm = mireds - reference;
    const uint8_t red = static_cast<uint8_t>(
        (static_cast<uint32_t>(warm) * 255U + range / 2U) / range);
    return {red, 0, 0, 255};
}

inline RgbwColor rgbwColorFromHueSaturation(uint8_t hue_value, uint8_t saturation_value, uint8_t white)
{
    const float hue = static_cast<float>(hue_value) * (360.0F / 254.0F);
    const float saturation = static_cast<float>(saturation_value) / 254.0F;
    if (saturation <= 0.0F)
    {
        return {255, 255, 255, white};
    }

    const float chroma = saturation;
    const float section = hue / 60.0F;
    const float intermediate = chroma * (1.0F - std::fabs(std::fmod(section, 2.0F) - 1.0F));
    float red = 0.0F;
    float green = 0.0F;
    float blue = 0.0F;
    if (section < 1.0F)
    {
        red = chroma;
        green = intermediate;
    }
    else if (section < 2.0F)
    {
        red = intermediate;
        green = chroma;
    }
    else if (section < 3.0F)
    {
        green = chroma;
        blue = intermediate;
    }
    else if (section < 4.0F)
    {
        green = intermediate;
        blue = chroma;
    }
    else if (section < 5.0F)
    {
        red = intermediate;
        blue = chroma;
    }
    else
    {
        red = chroma;
        blue = intermediate;
    }

    const float offset = 1.0F - chroma;
    return {
        rgbwColorComponent((red + offset) * 255.0F),
        rgbwColorComponent((green + offset) * 255.0F),
        rgbwColorComponent((blue + offset) * 255.0F),
        white,
    };
}
