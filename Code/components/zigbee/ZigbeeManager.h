#pragma once

#include <cstdint>

#include "button_events.hpp"
#include "esp_err.h"

esp_err_t zigbee_app_start();
void zigbee_report_button_event(uint8_t button_index, ButtonEvent event);
void zigbee_leave_network();
