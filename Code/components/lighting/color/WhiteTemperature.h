#pragma once

#include <cstdint>

enum class WhiteTemperature : uint8_t { Warm = 0, Neutral = 1, Cold = 2 };

inline bool validWhiteTemperature(uint8_t value)
{
    return value <= static_cast<uint8_t>(WhiteTemperature::Cold);
}

inline uint16_t whiteTemperatureMireds(WhiteTemperature temperature)
{
    constexpr uint16_t presets[] = {370, 250, 154};
    return presets[static_cast<uint8_t>(temperature)];
}
