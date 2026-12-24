#pragma once

#include <cstdint>

enum class ButtonEvent : uint8_t {
    SinglePress,
    DoublePress,
    LongPress
};

using ButtonEventCallback = void (*)(uint8_t button_index, ButtonEvent event, void *context);

struct ButtonTiming {
    uint32_t debounce_ms;
    uint32_t double_press_ms;
    uint32_t long_press_ms;
};

class ButtonEvents {
public:
    ButtonEvents(uint8_t button_index, ButtonTiming timing, ButtonEventCallback callback, void *context);
    void update(uint32_t now_ms, bool pressed);

private:
    void emit(ButtonEvent event) const;

    const uint8_t button_index_;
    const ButtonTiming timing_;
    ButtonEventCallback callback_;
    void *context_;
    bool raw_pressed_{false};
    bool stable_pressed_{false};
    bool long_press_emitted_{false};
    bool waiting_for_second_press_{false};
    bool second_press_active_{false};
    uint32_t raw_changed_at_{0};
    uint32_t pressed_at_{0};
    uint32_t first_release_at_{0};
};
