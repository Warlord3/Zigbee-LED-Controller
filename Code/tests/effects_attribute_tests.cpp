#include <cassert>
#include <cstdint>

#include "EffectsAttributeWriter.h"
#include "ZigbeeClusters.h"
#include "ezbee/zcl/zcl_general_cmd.h"

namespace
{
EffectsAttributeWriter *writer;
ezb_zcl_status_t next_status = EZB_ZCL_STATUS_SUCCESS;
unsigned internal_callbacks = 0;
uint8_t stored_effect = 3;
uint32_t stored_status = 0;
ezb_err_t next_report_status = EZB_ERR_NONE;
unsigned reports = 0;
}

ezb_err_t ezb_zcl_report_attr_cmd_req(const ezb_zcl_report_attr_cmd_t *command)
{
    assert(!writer->isUpdating());
    assert(command->cmd_ctrl.dst_addr.addr_mode == EZB_ADDR_MODE_NONE);
    assert(command->cmd_ctrl.src_ep == 10 && command->cmd_ctrl.cluster_id == kEffectsClusterId);
    assert(command->cmd_ctrl.fc.direction == EZB_ZCL_CMD_DIRECTION_TO_CLI);
    assert(command->payload.attr_id == kEffectAttributeId && stored_effect == 0);
    ++reports;
    return next_report_status;
}

ezb_zcl_status_t ezb_zcl_set_attr_value(uint8_t endpoint, uint16_t cluster, uint8_t role,
                                       uint16_t attribute, uint16_t manufacturer, void *value,
                                       bool check_access)
{
    assert(endpoint == 10 && cluster == kEffectsClusterId && role == EZB_ZCL_CLUSTER_SERVER);
    assert(manufacturer == EZB_ZCL_STD_MANUF_CODE && !check_access);
    assert(writer->isUpdating());
    ++internal_callbacks;
    if (next_status == EZB_ZCL_STATUS_SUCCESS)
    {
        if (attribute == kEffectAttributeId)
            stored_effect = *static_cast<uint8_t *>(value);
        else
        {
            assert(attribute == kLedStatusAttributeId);
            stored_status = *static_cast<uint32_t *>(value);
        }
    }
    return next_status;
}

int main()
{
    EffectsAttributeWriter instance(10);
    writer = &instance;
    assert(!instance.isUpdating());

    uint8_t effect = 0;
    assert(instance.set(kEffectAttributeId, &effect) == EZB_ZCL_STATUS_SUCCESS);
    assert(stored_effect == 0 && internal_callbacks == 1 && !instance.isUpdating());
    assert(instance.reportEffect() == EZB_ERR_NONE && reports == 1);
    next_report_status = EZB_ERR_FAIL;
    assert(instance.reportEffect() == EZB_ERR_FAIL && reports == 2);

    uint32_t status = 0x1234;
    assert(instance.set(kLedStatusAttributeId, &status) == EZB_ZCL_STATUS_SUCCESS);
    assert(stored_status == status && internal_callbacks == 2 && !instance.isUpdating());

    next_status = EZB_ZCL_STATUS_FAIL;
    effect = 3;
    assert(instance.set(kEffectAttributeId, &effect) == EZB_ZCL_STATUS_FAIL);
    assert(stored_effect == 0 && internal_callbacks == 3 && !instance.isUpdating());
}
