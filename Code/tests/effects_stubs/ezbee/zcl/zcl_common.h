#pragma once

#include <cstdint>

using ezb_zcl_status_t = uint8_t;
using ezb_err_t = int;
constexpr ezb_err_t EZB_ERR_NONE = 0;
constexpr ezb_err_t EZB_ERR_FAIL = 1;
constexpr uint8_t EZB_ZCL_CLUSTER_SERVER = 1;
constexpr uint16_t EZB_ZCL_STD_MANUF_CODE = 0;
constexpr ezb_zcl_status_t EZB_ZCL_STATUS_SUCCESS = 0;
constexpr ezb_zcl_status_t EZB_ZCL_STATUS_FAIL = 1;

ezb_zcl_status_t ezb_zcl_set_attr_value(uint8_t endpoint, uint16_t cluster, uint8_t role,
                                       uint16_t attribute, uint16_t manufacturer, void *value,
                                       bool check_access);
