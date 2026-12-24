#pragma once
#include "mock_ota_platform.hpp"

using ezb_af_ep_desc_t = void *;
using ezb_zcl_cluster_desc_t = void *;
using ezb_err_t = int;
struct ezb_zcl_ota_upgrade_cluster_client_config_t {
    uint64_t upgrade_server_id;
    uint32_t file_offset;
    uint8_t image_upgrade_status;
    uint16_t manufacturer_id;
    uint16_t image_type_id;
};
constexpr uint64_t EZB_ZCL_OTA_UPGRADE_UPGRADE_SERVER_ID_DEFAULT_VALUE = UINT64_MAX;
constexpr int EZB_ZCL_OTA_UPGRADE_IMAGE_UPGRADE_STATUS_DEFAULT_VALUE = 0;
constexpr int EZB_ZCL_CLUSTER_CLIENT = 1;
constexpr int EZB_ZCL_ATTR_OTA_UPGRADE_CURRENT_FILE_VERSION_ID = 2;
ezb_zcl_cluster_desc_t ezb_zcl_ota_upgrade_create_cluster_desc(const void *, uint8_t);
ezb_err_t ezb_zcl_ota_upgrade_cluster_desc_add_attr(ezb_zcl_cluster_desc_t, uint16_t, const void *);
ezb_err_t ezb_af_endpoint_add_cluster_desc(ezb_af_ep_desc_t, ezb_zcl_cluster_desc_t);
esp_err_t esp_zigbee_err_to_esp(ezb_err_t);
