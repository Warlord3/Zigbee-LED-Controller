#pragma once

#include <array>
#include <cstdint>

constexpr std::array<uint8_t, 11> zigbeeFirmwareVersion(uint32_t version)
{
    std::array<uint8_t, 11> result{};
    uint32_t remaining = version;
    do
    {
        ++result[0];
        remaining /= 10;
    } while (remaining != 0);

    for (uint8_t index = result[0]; index > 0; --index)
    {
        result[index] = static_cast<uint8_t>('0' + version % 10);
        version /= 10;
    }
    return result;
}
