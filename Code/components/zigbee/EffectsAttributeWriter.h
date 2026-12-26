#pragma once

#include <cstdint>

#include "ezbee/zcl/zcl_common.h"

class EffectsAttributeWriter
{
public:
    explicit EffectsAttributeWriter(uint8_t endpoint) : endpoint_(endpoint) {}

    ezb_zcl_status_t set(uint16_t attribute, void *value);
    ezb_err_t reportEffect();
    ezb_err_t report(uint16_t attribute);
    bool isUpdating() const { return updating_; }

private:
    uint8_t endpoint_;
    bool updating_{false};
};
