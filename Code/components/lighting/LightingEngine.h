#pragma once

#include <cstdint>

#include "LightingState.h"
#include "rgbw_led.hpp"

enum class LightingNetworkIndicator : uint8_t { None, Searching, Joined };

// Effect time that only advances while running, so effects resume where they paused.
class LightingEffectClock
{
public:
    void restart(int64_t now_us)
    {
        accumulated_us_ = 0;
        since_us_ = now_us;
    }

    void setRunning(bool running, int64_t now_us)
    {
        if (running == running_)
            return;
        if (running_)
            accumulated_us_ += now_us - since_us_;
        since_us_ = now_us;
        running_ = running;
    }

    uint64_t elapsedMs(int64_t now_us) const
    {
        return static_cast<uint64_t>(accumulated_us_ + (running_ ? now_us - since_us_ : 0)) / 1000U;
    }

private:
    int64_t accumulated_us_{0};
    int64_t since_us_{0};
    bool running_{false};
};

RgbwColor lightingRender(const LightingState &state, uint64_t elapsed_ms);
RgbwColor lightingBlend(const RgbwColor &from, const RgbwColor &to, uint32_t elapsed_ms, uint32_t duration_ms);
bool lightingRenderNetworkIndicator(LightingNetworkIndicator indicator, uint32_t elapsed_ms, RgbwColor &color);
