#pragma once

#include "esp_err.h"

esp_err_t ota_boot_check_start();
bool ota_boot_check_is_trial_boot();
void ota_boot_check_local_ready();
void ota_boot_check_zigbee_ready();
void ota_boot_check_failed();
