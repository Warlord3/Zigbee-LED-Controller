#include <cassert>

#include "LightingEngine.h"
#include "rgbw_color_math.hpp"

int main()
{
    const RgbwColor logical{10, 20, 30, 40};
    RgbwColor output = colorForOutput(logical, ColorOrder::Rgbw);
    assert(output.red == 10 && output.green == 20 && output.blue == 30 && output.white == 40);
    output = colorForOutput(logical, ColorOrder::Grbw);
    assert(output.red == 20 && output.green == 10 && output.blue == 30 && output.white == 40);
    assert(validColorOrder(0) && validColorOrder(1) && !validColorOrder(2) && !validColorOrder(255));

    LightingState state{};
    assert(state.color_order == ColorOrder::Grbw);
    state.on = true;
    state.color_mode = LightingColorMode::HueSaturation;
    state.hue = 0;
    state.saturation = 254;
    state.white = 100;
    state.speed = 255;

    RgbwColor color = lightingRender(state, 0);
    assert(color.red == 255 && color.green == 0 && color.blue == 0 && color.white == 100);
    state.color_mode = LightingColorMode::Temperature;
    state.temperature = 500;
    const RgbwColor warm = rgbwColorFromMireds(500, 100);
    color = lightingRender(state, 0);
    assert(color.red == warm.red && color.green == warm.green &&
           color.blue == warm.blue && color.white == warm.white);
    state.color_mode = LightingColorMode::HueSaturation;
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
    state.speed = 255;
    state.effect = LightingEffect::Breathing;
    color = lightingRender(state, 0);
    assert(color.red == 0 && color.white == 0);
    color = lightingRender(state, 500);
    assert(color.red == 255 && color.white == 100);
    state.effect = LightingEffect::Fire;
    color = lightingRender(state, 500);
    assert(color.red >= 160 && color.red <= 254 && color.green == color.red / 3);
    assert(color.blue == 0 && color.white == 0);
    output = colorForOutput(color, ColorOrder::Grbw);
    assert(output.red == color.green && output.green == color.red);
}
