#pragma once

#include <cstdint>

#include "LightingState.h"
#include "rgbw_led.hpp"

enum class LightingNetworkIndicator : uint8_t { None, Searching, Joined };

RgbwColor lightingRender(const LightingState &state, uint32_t elapsed_ms);
RgbwColor lightingBlend(const RgbwColor &from, const RgbwColor &to, uint32_t elapsed_ms, uint32_t duration_ms);
bool lightingRenderNetworkIndicator(LightingNetworkIndicator indicator, uint32_t elapsed_ms, RgbwColor &color);
