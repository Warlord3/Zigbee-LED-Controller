#pragma once

#include "esp_zigbee.h"
#include "ezbee/zcl/cluster/ota_upgrade.h"
#include "zigbee_firmware_version.hpp"

constexpr uint16_t kOtaManufacturer = 0x1234;
constexpr uint16_t kOtaImageType = 0x0001;
constexpr uint32_t kOtaFileVersion = RGBW_OTA_FILE_VERSION;

esp_err_t zigbee_ota_add_cluster(ezb_af_ep_desc_t endpoint);
void zigbee_ota_handle_progress(ezb_zcl_ota_upgrade_client_progress_message_t *message);
void zigbee_ota_handle_query(ezb_zcl_ota_upgrade_query_next_image_rsp_message_t *message);
