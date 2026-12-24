#pragma once

#include <cstdint>

#include "esp_err.h"

struct RgbwColor {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t white;
};

class RgbwEncoder {
public:
    virtual ~RgbwEncoder() = default;
    virtual esp_err_t encode(const RgbwColor &color) = 0;
};

class RgbwLed {
public:
    explicit RgbwLed(RgbwEncoder &encoder) : encoder_(encoder) {}

    esp_err_t setColor(const RgbwColor &color)
    {
        const esp_err_t err = encoder_.encode(color);
        if (err == ESP_OK) {
            color_ = color;
        }
        return err;
    }

    const RgbwColor &color() const { return color_; }

private:
    RgbwEncoder &encoder_;
    RgbwColor color_{0, 0, 0, 0};
};
