#include <cassert>

#include "SceneCodec.h"

int main()
{
    LightingState state{};
    state.on = true;
    state.level = 100;
    state.color_mode = LightingColorMode::Temperature;
    state.temperature = 400;
    state.effect = LightingEffect::Fire;
    state.speed = 200;
    uint8_t encoded[12];
    sceneEncodePrivate(state, encoded);
    SceneChanges changes{LightingState{}};
    assert(sceneDecodeField(changes, kEffectsClusterId, encoded, sizeof(encoded)));
    assert(changes.color && changes.effect && changes.state.color_mode == LightingColorMode::Temperature);
    assert(changes.state.temperature == 400 && changes.state.effect == LightingEffect::Fire && changes.state.speed == 200);

    const LightingEffect sun_effects[] = {LightingEffect::Sunrise, LightingEffect::Sunset, LightingEffect::SunCycle};
    for (const LightingEffect effect : sun_effects)
    {
        state.effect = effect;
        sceneEncodePrivate(state, encoded);
        assert(sceneDecodeField(changes, kEffectsClusterId, encoded, sizeof(encoded)));
        assert(changes.state.effect == effect && changes.state.speed == 200);
    }
    encoded[10] = 7;
    assert(!sceneDecodeField(changes, kEffectsClusterId, encoded, sizeof(encoded)));
    encoded[10] = static_cast<uint8_t>(LightingEffect::SunCycle);
    encoded[11] = 0;
    assert(!sceneDecodeField(changes, kEffectsClusterId, encoded, sizeof(encoded)));
    assert(!sceneDecodeField(changes, kEffectsClusterId, encoded, sizeof(encoded) - 1));
    const uint8_t on[] = {1};
    const uint8_t level[] = {42};
    const uint8_t xy[] = {0x00, 0x40, 0x00, 0x40};
    SceneChanges standard{state};
    assert(sceneDecodeField(standard, 0x0006, on, sizeof(on)));
    assert(sceneDecodeField(standard, 0x0008, level, sizeof(level)));
    assert(sceneDecodeField(standard, 0x0300, xy, sizeof(xy)));
    assert(standard.on && standard.level && standard.color && !standard.effect);
    assert(standard.state.on && standard.state.level == 42 && standard.state.x == 0x4000 && standard.state.y == 0x4000);
    assert(standard.state.color_mode == LightingColorMode::Xy);
    const uint8_t invalid_xy[] = {0, 0, 0, 0};
    assert(!sceneDecodeField(standard, 0x0300, invalid_xy, sizeof(invalid_xy)));
    assert(!sceneDecodeField(standard, 0x0006, nullptr, 1));

    uint8_t hs[13] = {};
    hs[4] = 0xff;
    hs[5] = 0xff;
    hs[6] = 127;
    assert(sceneDecodeField(standard, 0x0300, hs, sizeof(hs)));
    assert(standard.state.color_mode == LightingColorMode::HueSaturation);
    assert(standard.state.hue == 254 && standard.state.saturation == 127);
    uint8_t temperature[13] = {};
    sceneWrite16(temperature + 11, 500);
    assert(sceneDecodeField(standard, 0x0300, temperature, sizeof(temperature)));
    assert(standard.state.color_mode == LightingColorMode::Temperature && standard.state.temperature == 500);
    sceneWrite16(temperature + 11, 501);
    assert(!sceneDecodeField(standard, 0x0300, temperature, sizeof(temperature)));
    assert(sceneDecodeField(standard, 0x1234, nullptr, 0));
}
