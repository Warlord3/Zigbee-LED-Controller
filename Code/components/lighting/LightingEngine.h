#pragma once

#include <cstdint>

#include "LightingState.h"
#include "rgbw_led.hpp"

RgbwColor lightingRender(const LightingState &state, uint32_t elapsed_ms);
RgbwColor lightingBlend(const RgbwColor &from, const RgbwColor &to, uint32_t elapsed_ms, uint32_t duration_ms);
