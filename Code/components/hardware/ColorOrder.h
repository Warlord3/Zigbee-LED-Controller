#pragma once

#include <cstdint>

#include "rgbw_led.hpp"

enum class ColorOrder : uint8_t { Rgbw = 0, Grbw = 1 };

inline bool validColorOrder(uint8_t value)
{
    return value == static_cast<uint8_t>(ColorOrder::Rgbw) ||
           value == static_cast<uint8_t>(ColorOrder::Grbw);
}

inline RgbwColor colorForOutput(const RgbwColor &color, ColorOrder order)
{
    if (order == ColorOrder::Grbw)
        return {color.green, color.red, color.blue, color.white};
    return color;
}
