#include "LightingEngine.h"

#include <cmath>

#include "rgbw_color_math.hpp"

namespace
{
    float gammaCorrect(float value)
    {
        return value <= 0.0031308F ? value * 12.92F : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
    }

    RgbwColor xyToRgb(const LightingState &state)
    {
        const float x = static_cast<float>(state.x) / UINT16_MAX;
        const float y = static_cast<float>(state.y) / UINT16_MAX;
        if (y <= 0.0F || x + y > 1.0F)
            return {0, 0, 0, state.white};

        const float X = x / y;
        const float Z = (1.0F - x - y) / y;
        const float red = 3.2406F * X - 1.5372F - 0.4986F * Z;
        const float green = -0.9689F * X + 1.8758F + 0.0415F * Z;
        const float blue = 0.0557F * X - 0.2040F + 1.0570F * Z;
        const float maximum = fmaxf(red, fmaxf(green, blue));
        if (maximum <= 0.0F)
            return {0, 0, 0, state.white};
        const float factor = 1.0F / maximum;
        return {rgbwColorComponent(gammaCorrect(red * factor) * 255.0F),
                rgbwColorComponent(gammaCorrect(green * factor) * 255.0F),
                rgbwColorComponent(gammaCorrect(blue * factor) * 255.0F), state.white};
    }

    uint8_t scale(uint8_t value, uint16_t factor)
    {
        return static_cast<uint8_t>((static_cast<uint16_t>(value) * factor) / 254U);
    }
}

RgbwColor lightingRender(const LightingState &state, uint64_t elapsed_ms)
{
    RgbwColor color{};
    switch (state.color_mode)
    {
    case LightingColorMode::Xy:
        color = xyToRgb(state);
        break;
    case LightingColorMode::HueSaturation:
        color = rgbwColorFromHueSaturation(state.hue, state.saturation, state.white);
        break;
    case LightingColorMode::Temperature:
        color = rgbwTemperatureMix(state.temperature, state.white_temperature);
        break;
    }

    // Speed 1..255 maps to a cycle from 30 seconds to 1 second.
    const uint8_t normalized_speed = state.speed == 0 ? 1U : state.speed;
    const uint32_t period = 30000U - (static_cast<uint32_t>(normalized_speed - 1U) * 29000U / 254U);
    const uint32_t phase = static_cast<uint32_t>(elapsed_ms % period);
    if (state.effect == LightingEffect::Rainbow)
    {
        color = rgbwColorFromHueSaturation(static_cast<uint8_t>(phase * 254U / period), 254, state.white);
    }
    else if (state.effect == LightingEffect::Breathing)
    {
        const uint32_t half = period / 2U;
        const uint16_t factor = static_cast<uint16_t>((phase <= half ? phase : period - phase) * 254U / half);
        color = {scale(color.red, factor), scale(color.green, factor),
                 scale(color.blue, factor), scale(color.white, factor)};
    }
    else if (state.effect == LightingEffect::Fire)
    {
        uint32_t sample = static_cast<uint32_t>(elapsed_ms / (period / 40U));
        sample ^= sample << 13;
        sample ^= sample >> 17;
        sample ^= sample << 5;
        const uint8_t flicker = static_cast<uint8_t>(160U + sample % 95U);
        color = {flicker, static_cast<uint8_t>(flicker / 8U), 0, 0};
    }
    else if (state.effect == LightingEffect::Sunrise || state.effect == LightingEffect::Sunset ||
             state.effect == LightingEffect::SunCycle)
    {
        constexpr RgbwColor horizon{255, 40, 0, 0};
        constexpr RgbwColor daylight{40, 0, 0, 255};
        const uint32_t duration = 1800000U - (static_cast<uint32_t>(normalized_speed - 1U) * 1740000U / 254U);
        uint32_t progress;
        if (state.effect == LightingEffect::SunCycle)
        {
            const uint32_t sun_phase = static_cast<uint32_t>(elapsed_ms % (2U * duration));
            progress = sun_phase <= duration ? sun_phase : 2U * duration - sun_phase;
        }
        else
        {
            progress = elapsed_ms >= duration ? duration : static_cast<uint32_t>(elapsed_ms);
            if (state.effect == LightingEffect::Sunset)
                progress = duration - progress;
        }
        const uint32_t fade_duration = duration / 4U;
        if (progress <= fade_duration)
            color = lightingBlend(RgbwColor{0, 0, 0, 0}, horizon, progress, fade_duration);
        else
            color = lightingBlend(horizon, daylight, progress - fade_duration, duration - fade_duration);
    }

    const uint16_t level = state.on ? state.level : 0;
    return {scale(color.red, level), scale(color.green, level),
            scale(color.blue, level), scale(color.white, level)};
}

RgbwColor lightingBlend(const RgbwColor &from, const RgbwColor &to, uint32_t elapsed_ms, uint32_t duration_ms)
{
    if (duration_ms == 0 || elapsed_ms >= duration_ms)
        return to;
    const auto blend = [elapsed_ms, duration_ms](uint8_t a, uint8_t b)
    {
        return static_cast<uint8_t>((static_cast<uint64_t>(a) * (duration_ms - elapsed_ms) +
                                     static_cast<uint64_t>(b) * elapsed_ms) /
                                    duration_ms);
    };
    return {blend(from.red, to.red), blend(from.green, to.green),
            blend(from.blue, to.blue), blend(from.white, to.white)};
}

bool lightingRenderNetworkIndicator(LightingNetworkIndicator indicator, uint32_t elapsed_ms, RgbwColor &color)
{
    if (indicator == LightingNetworkIndicator::Searching)
    {
        constexpr uint32_t half_period_ms = 1000;
        const uint32_t phase = elapsed_ms % (2 * half_period_ms);
        const uint32_t brightness = (phase <= half_period_ms ? phase : 2 * half_period_ms - phase) * 255U / half_period_ms;
        color = {0, 0, static_cast<uint8_t>(brightness), 0};
        return true;
    }
    if (indicator == LightingNetworkIndicator::Joined && elapsed_ms < 2000)
    {
        color = {0, 255, 0, 0};
        return true;
    }
    return false;
}
