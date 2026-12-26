#pragma once

#include <cstdint>

#include "LightingState.h"
#include "rgbw_led.hpp"

RgbwColor lightingRender(const LightingState &state, uint32_t elapsed_ms);
