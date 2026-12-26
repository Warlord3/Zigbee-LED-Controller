#pragma once

#include <cstdint>

constexpr uint32_t rgbwPwmDuty(uint8_t value, uint32_t max_duty)
{
    return (static_cast<uint64_t>(value) * max_duty + UINT8_MAX / 2) / UINT8_MAX;
}
