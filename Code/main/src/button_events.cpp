#include "button_events.hpp"

ButtonEvents::ButtonEvents(uint8_t button_index, ButtonTiming timing, ButtonEventCallback callback, void *context)
    : button_index_(button_index), timing_(timing), callback_(callback), context_(context)
{
}

void ButtonEvents::emit(ButtonEvent event) const
{
    if (callback_ != nullptr) {
        callback_(button_index_, event, context_);
    }
}

void ButtonEvents::update(uint32_t now_ms, bool pressed)
{
    if (pressed != raw_pressed_) {
        raw_pressed_ = pressed;
        raw_changed_at_ = now_ms;
    }

    if (waiting_for_second_press_ && !stable_pressed_ &&
        static_cast<uint32_t>(now_ms - first_release_at_) >= timing_.double_press_ms) {
        waiting_for_second_press_ = false;
        emit(ButtonEvent::SinglePress);
    }

    if (raw_pressed_ != stable_pressed_ &&
        static_cast<uint32_t>(now_ms - raw_changed_at_) >= timing_.debounce_ms) {
        stable_pressed_ = raw_pressed_;
        if (stable_pressed_) {
            second_press_active_ = waiting_for_second_press_;
            waiting_for_second_press_ = false;
            pressed_at_ = now_ms;
            long_press_emitted_ = false;
        } else if (long_press_emitted_) {
            second_press_active_ = false;
        } else if (second_press_active_) {
            second_press_active_ = false;
            emit(ButtonEvent::DoublePress);
        } else {
            waiting_for_second_press_ = true;
            first_release_at_ = now_ms;
        }
    }

    if (stable_pressed_ && raw_pressed_ && !long_press_emitted_ &&
        static_cast<uint32_t>(now_ms - pressed_at_) >= timing_.long_press_ms) {
        if (second_press_active_) {
            emit(ButtonEvent::SinglePress);
        }
        long_press_emitted_ = true;
        waiting_for_second_press_ = false;
        second_press_active_ = false;
        emit(ButtonEvent::LongPress);
    }
}
