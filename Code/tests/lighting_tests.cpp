#include <cassert>

#include "LightingEngine.h"
#include "rgbw_color_math.hpp"

int main()
{
    RgbwColor indicator{};
    assert(!lightingRenderNetworkIndicator(LightingNetworkIndicator::None, 0, indicator));
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Searching, 0, indicator));
    assert(indicator.red == 0 && indicator.green == 0 && indicator.blue == 0 && indicator.white == 0);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Searching, 500, indicator));
    assert(indicator.blue == 127);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Searching, 1000, indicator));
    assert(indicator.blue == 255);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Searching, 1500, indicator));
    assert(indicator.blue == 127);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Searching, 2000, indicator));
    assert(indicator.blue == 0);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Joined, 0, indicator));
    assert(indicator.red == 0 && indicator.green == 255 && indicator.blue == 0 && indicator.white == 0);
    assert(lightingRenderNetworkIndicator(LightingNetworkIndicator::Joined, 1999, indicator));
    assert(!lightingRenderNetworkIndicator(LightingNetworkIndicator::Joined, 2000, indicator));

    const RgbwColor start{0, 100, 200, 255};
    const RgbwColor end{200, 0, 100, 0};
    RgbwColor blended = lightingBlend(start, end, 0, 1000);
    assert(blended.red == 0 && blended.green == 100 && blended.blue == 200 && blended.white == 255);
    blended = lightingBlend(start, end, 500, 1000);
    assert(blended.red == 100 && blended.green == 50 && blended.blue == 150 && blended.white == 127);
    blended = lightingBlend(start, end, 1000, 1000);
    assert(blended.red == 200 && blended.green == 0 && blended.blue == 100 && blended.white == 0);
    blended = lightingBlend(start, end, 0, 0);
    assert(blended.red == 200 && blended.green == 0 && blended.blue == 100 && blended.white == 0);
    const RgbwColor logical{10, 20, 30, 40};
    RgbwColor output = colorForOutput(logical, ColorOrder::Rgbw);
    assert(output.red == 10 && output.green == 20 && output.blue == 30 && output.white == 40);
    output = colorForOutput(logical, ColorOrder::Grbw);
    assert(output.red == 20 && output.green == 10 && output.blue == 30 && output.white == 40);
    assert(validColorOrder(0) && validColorOrder(1) && !validColorOrder(2) && !validColorOrder(255));

    LightingEffectClock clock;
    clock.restart(1000000);
    assert(clock.elapsedMs(5000000) == 0);
    clock.setRunning(true, 5000000);
    clock.setRunning(true, 6000000);
    assert(clock.elapsedMs(7000000) == 2000);
    clock.setRunning(false, 7000000);
    assert(clock.elapsedMs(60000000) == 2000);
    clock.setRunning(true, 60000000);
    assert(clock.elapsedMs(61000000) == 3000);
    clock.restart(61000000);
    assert(clock.elapsedMs(62000000) == 1000);
    clock.setRunning(false, 62000000);
    clock.restart(70000000);
    assert(clock.elapsedMs(80000000) == 0);

    LightingState state{};
    assert(state.color_order == ColorOrder::Grbw);
    assert(state.white_temperature == WhiteTemperature::Warm);
    state.on = true;
    state.color_mode = LightingColorMode::HueSaturation;
    state.hue = 0;
    state.saturation = 254;
    state.white = 100;
    state.speed = 255;

    RgbwColor color = lightingRender(state, 0);
    assert(color.red == 255 && color.green == 0 && color.blue == 0 && color.white == 100);
    state.color_mode = LightingColorMode::Temperature;
    assert(whiteTemperatureMireds(WhiteTemperature::Warm) == 370);
    assert(whiteTemperatureMireds(WhiteTemperature::Neutral) == 250);
    assert(whiteTemperatureMireds(WhiteTemperature::Cold) == 154);
    const WhiteTemperature presets[] = {WhiteTemperature::Warm, WhiteTemperature::Neutral, WhiteTemperature::Cold};
    const uint8_t levels[] = {0, 127, 254};
    for (const WhiteTemperature preset : presets)
    {
        state.white_temperature = preset;
        state.temperature = whiteTemperatureMireds(preset);
        color = lightingRender(state, 0);
        assert(color.red == 0 && color.green == 0 && color.blue == 0 && color.white == 255);
        state.temperature = kMinColorTemperatureMireds;
        color = lightingRender(state, 0);
        assert(color.red == 0 && color.green == 0 && color.blue > 0 && color.white == 255);
        state.temperature = kMaxColorTemperatureMireds;
        color = lightingRender(state, 0);
        assert(color.red == 255 && color.green == 0 && color.blue == 0 && color.white == 255);
        for (const uint8_t level : levels)
        {
            state.level = level;
            for (uint16_t temperature = kMinColorTemperatureMireds;
                 temperature <= kMaxColorTemperatureMireds; ++temperature)
            {
                state.temperature = temperature;
                color = lightingRender(state, 0);
                assert(color.white == static_cast<uint16_t>(255U * level) / 254U);
            }
        }
        state.level = 254;
    }
    state.temperature = 250;
    state.white_temperature = WhiteTemperature::Warm;
    color = lightingRender(state, 0);
    assert(color.white == 255 && color.blue > 0 && color.red == 0 && color.green == 0);
    state.white_temperature = WhiteTemperature::Neutral;
    color = lightingRender(state, 0);
    assert(color.white == 255 && color.blue == 0 && color.red == 0 && color.green == 0);
    state.white_temperature = WhiteTemperature::Cold;
    color = lightingRender(state, 0);
    assert(color.white == 255 && color.red > 0 && color.green == 0 && color.blue == 0);
    state.temperature = 153;
    color = lightingRender(state, 0);
    assert(color.white == 255 && color.blue <= 1);
    state.white_temperature = WhiteTemperature::Warm;
    state.temperature = 435;
    const RgbwColor middle = lightingRender(state, 0);
    assert(middle.red > 0 && middle.green == 0 && middle.blue == 0 && middle.white == 255);
    state.white = 0;
    color = lightingRender(state, 0);
    assert(color.red == middle.red && color.green == middle.green &&
           color.blue == middle.blue && color.white == middle.white);
    state.on = false;
    color = lightingRender(state, 0);
    assert(color.red == 0 && color.green == 0 && color.blue == 0 && color.white == 0);
    state.on = true;
    state.effect = LightingEffect::Breathing;
    color = lightingRender(state, 500);
    assert(color.red == middle.red && color.green == middle.green &&
           color.blue == middle.blue && color.white == middle.white);
    state.effect = LightingEffect::Static;
    state.level = 127;
    color = lightingRender(state, 0);
    assert(color.red == middle.red / 2 && color.green == middle.green / 2 &&
           color.blue == middle.blue / 2 && color.white == middle.white / 2);
    state.level = 254;
    state.temperature = kMaxColorTemperatureMireds;
    color = lightingRender(state, 0);
    assert(color.red == 255 && color.green == 0 && color.blue == 0 && color.white == 255);
    state.temperature = 0;
    color = lightingRender(state, 0);
    assert(color.red == 0 && color.green == 0 && color.blue > 0 && color.white == 255);
    state.temperature = UINT16_MAX;
    color = lightingRender(state, 0);
    assert(color.red == 255 && color.white == 255);
    state.temperature = 400;
    const RgbwColor warm400 = lightingRender(state, 0);
    state.temperature = 500;
    const RgbwColor warm500 = lightingRender(state, 0);
    assert(warm500.red > warm400.red && warm400.red > 0);
    assert(warm400.green == 0 && warm500.green == 0 && warm400.blue == 0 && warm500.blue == 0);
    assert(warm400.white == 255 && warm500.white == 255);
    uint8_t previous_red = 0;
    for (uint16_t temperature = kMinColorTemperatureMireds;
         temperature <= kMaxColorTemperatureMireds; ++temperature)
    {
        state.temperature = temperature;
        color = lightingRender(state, 0);
        assert(color.red >= previous_red && color.white == 255);
        previous_red = color.red;
    }
    assert(!validWhiteTemperature(3) && !validWhiteTemperature(255));
    state.color_mode = LightingColorMode::HueSaturation;
    state.white = 100;
    state.level = 127;
    color = lightingRender(state, 0);
    assert(color.red == 127 && color.white == 50);
    state.on = false;
    color = lightingRender(state, 500);
    assert(color.red == 0 && color.green == 0 && color.blue == 0 && color.white == 0);

    state.on = true;
    state.level = 254;
    state.effect = LightingEffect::Rainbow;
    color = lightingRender(state, 0);
    assert(color.red == 255 && color.green == 0 && color.blue == 0 && color.white == 100);
    color = lightingRender(state, 333);
    assert(color.green > 250 && color.red < 5 && color.blue < 5);
    state.speed = 1;
    color = lightingRender(state, 333);
    assert(color.red > color.green && color.green > 0);
    color = lightingRender(state, 15000);
    assert(color.green > 250 && color.blue > 250 && color.red < 5);
    state.speed = 255;
    color = lightingRender(state, 500);
    assert(color.green > 250 && color.blue > 250 && color.red < 5);
    state.speed = 255;
    state.effect = LightingEffect::Breathing;
    color = lightingRender(state, 0);
    assert(color.red == 0 && color.white == 0);
    color = lightingRender(state, 500);
    assert(color.red == 255 && color.white == 100);
    state.effect = LightingEffect::Fire;
    color = lightingRender(state, 500);
    assert(color.red >= 160 && color.red <= 254 && color.green > 0 && color.green * 6 < color.red);
    assert(color.blue == 0 && color.white == 0);
    output = colorForOutput(color, ColorOrder::Grbw);
    assert(output.red == color.green && output.green == color.red);

    state.effect = LightingEffect::Sunrise;
    state.speed = 255;
    const auto expect_sun = [&state](uint64_t elapsed, RgbwColor expected)
    {
        const RgbwColor actual = lightingRender(state, elapsed);
        assert(actual.red == expected.red && actual.green == expected.green &&
               actual.blue == expected.blue && actual.white == expected.white);
    };
    expect_sun(0, {0, 0, 0, 0});
    expect_sun(7500, {127, 20, 0, 0});
    expect_sun(15000, {255, 40, 0, 0});
    expect_sun(37500, {147, 20, 0, 127});
    expect_sun(60000, {40, 0, 0, 255});
    expect_sun(UINT64_C(5000000000), {40, 0, 0, 255});

    state.effect = LightingEffect::Sunset;
    expect_sun(0, {40, 0, 0, 255});
    expect_sun(22500, {147, 20, 0, 127});
    expect_sun(45000, {255, 40, 0, 0});
    expect_sun(52500, {127, 20, 0, 0});
    expect_sun(60000, {0, 0, 0, 0});
    expect_sun(UINT64_C(5000000000), {0, 0, 0, 0});

    state.effect = LightingEffect::SunCycle;
    expect_sun(0, {0, 0, 0, 0});
    expect_sun(15000, {255, 40, 0, 0});
    expect_sun(60000, {40, 0, 0, 255});
    expect_sun(105000, {255, 40, 0, 0});
    expect_sun(112500, {127, 20, 0, 0});
    expect_sun(120000, {0, 0, 0, 0});
    expect_sun(127500, {127, 20, 0, 0});
    expect_sun(UINT64_C(5000100000), {40, 0, 0, 255});

    state.effect = LightingEffect::Sunrise;
    state.speed = 1;
    expect_sun(225000, {127, 20, 0, 0});
    expect_sun(450000, {255, 40, 0, 0});
    expect_sun(1125000, {147, 20, 0, 127});
    expect_sun(1800000, {40, 0, 0, 255});
    state.speed = 128;
    expect_sun(232500, {255, 40, 0, 0});
    expect_sun(581250, {147, 20, 0, 127});
    expect_sun(930000, {40, 0, 0, 255});
    state.level = 127;
    expect_sun(232500, {127, 20, 0, 0});
    expect_sun(930000, {20, 0, 0, 127});
    state.on = false;
    expect_sun(232500, {0, 0, 0, 0});
    expect_sun(930000, {0, 0, 0, 0});
}
