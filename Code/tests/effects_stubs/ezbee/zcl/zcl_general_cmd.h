#pragma once

#include "zcl_common.h"

constexpr uint8_t EZB_ADDR_MODE_NONE = 0;
constexpr uint8_t EZB_ZCL_CMD_DIRECTION_TO_CLI = 1;

struct ezb_zcl_report_attr_cmd_t
{
    struct
    {
        struct { uint8_t addr_mode; } dst_addr;
        uint8_t src_ep;
        uint16_t cluster_id;
        struct { uint8_t direction; } fc;
    } cmd_ctrl;
    struct { uint16_t attr_id; } payload;
};

ezb_err_t ezb_zcl_report_attr_cmd_req(const ezb_zcl_report_attr_cmd_t *command);
