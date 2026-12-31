#pragma once

#include <cstdint>

#include "ColorOrder.h"
#include "WhiteTemperature.h"

enum class LightingColorMode : uint8_t { Xy, HueSaturation, Temperature };
enum class LightingEffect : uint8_t { Static, Rainbow, Breathing, Fire, Sunrise, Sunset, SunCycle };

struct LightingState
{
    bool on{false};
    uint8_t level{254};
    uint8_t white{0};
    uint8_t hue{0};
    uint8_t saturation{0};
    uint16_t x{0x616B};
    uint16_t y{0x607D};
    uint16_t temperature{250};
    WhiteTemperature white_temperature{WhiteTemperature::Warm};
    LightingColorMode color_mode{LightingColorMode::Xy};
    LightingEffect effect{LightingEffect::Static};
    uint8_t speed{128};
    // Changing this value restarts the current effect.
    uint8_t effect_restart{0};
    ColorOrder color_order{ColorOrder::Grbw};
};
