#pragma once
#include "esp_zigbee.h"

enum ezb_zcl_ota_upgrade_progress_t {
    EZB_ZCL_OTA_UPGRADE_PROGRESS_START,
    EZB_ZCL_OTA_UPGRADE_PROGRESS_RECEIVING,
    EZB_ZCL_OTA_UPGRADE_PROGRESS_CHECK,
    EZB_ZCL_OTA_UPGRADE_PROGRESS_APPLY,
    EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH,
    EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT
};
constexpr int EZB_ZCL_STATUS_SUCCESS = 0;
constexpr int EZB_ZCL_STATUS_ABORT = 1;
constexpr int EZB_ZCL_OTA_UPGRADE_STATUS_CODE_SUCCESS = 0;
struct ezb_zcl_ota_upgrade_client_progress_start_t {
    uint16_t manuf_code;
    uint16_t image_type;
    uint32_t file_version;
    uint32_t image_size;
};
struct ezb_zcl_ota_upgrade_client_progress_receiving_t {
    uint32_t file_offset;
    uint8_t block_size;
    uint8_t *block;
};
struct ota_identity {
    uint16_t manuf_code;
    uint16_t image_type;
    uint32_t file_version;
};
struct ezb_zcl_ota_upgrade_client_progress_message_t {
    struct {
        ezb_zcl_ota_upgrade_progress_t progress;
        ezb_zcl_ota_upgrade_client_progress_start_t start;
        ezb_zcl_ota_upgrade_client_progress_receiving_t receiving;
        ota_identity check;
        ota_identity apply;
    } in;
    struct { int result; } out;
};
struct ezb_zcl_ota_upgrade_query_next_image_rsp_message_t {
    struct {
        struct {
            uint8_t status;
            uint16_t manuf_code;
            uint16_t image_type;
            uint32_t file_version;
            uint32_t size;
        } image;
    } in;
    struct { int result; } out;
};
