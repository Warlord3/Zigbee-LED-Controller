#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#ifndef RGBW_VERSION_STRING
#define RGBW_VERSION_STRING "1.0.0.0"
#endif

#ifndef RGBW_OTA_FILE_VERSION
#define RGBW_OTA_FILE_VERSION 16777471
#endif

template <std::size_t N>
constexpr std::array<uint8_t, N> zigbeeFirmwareVersion(const char (&version)[N])
{
    static_assert(N > 1 && N <= 17, "Zigbee SWBuildID must contain 1 to 16 characters");
    std::array<uint8_t, N> result{};
    result[0] = static_cast<uint8_t>(N - 1);
    for (std::size_t index = 1; index < N; ++index)
        result[index] = static_cast<uint8_t>(version[index - 1]);
    return result;
}
