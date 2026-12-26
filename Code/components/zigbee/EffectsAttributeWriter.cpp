#include "EffectsAttributeWriter.h"

#include "ZigbeeClusters.h"
#include "ezbee/zcl/zcl_general_cmd.h"

ezb_zcl_status_t EffectsAttributeWriter::set(uint16_t attribute, void *value)
{
    // Runtime writes may synchronously invoke the custom-cluster callback.
    updating_ = true;
    const ezb_zcl_status_t status = ezb_zcl_set_attr_value(
        endpoint_, kEffectsClusterId, EZB_ZCL_CLUSTER_SERVER, attribute,
        EZB_ZCL_STD_MANUF_CODE, value, false);
    updating_ = false;
    return status;
}

ezb_err_t EffectsAttributeWriter::reportEffect()
{
    return report(kEffectAttributeId);
}

ezb_err_t EffectsAttributeWriter::report(uint16_t attribute)
{
    ezb_zcl_report_attr_cmd_t command{};
    command.cmd_ctrl.dst_addr.addr_mode = EZB_ADDR_MODE_NONE;
    command.cmd_ctrl.src_ep = endpoint_;
    command.cmd_ctrl.cluster_id = kEffectsClusterId;
    command.cmd_ctrl.fc.direction = EZB_ZCL_CMD_DIRECTION_TO_CLI;
    command.payload.attr_id = attribute;
    return ezb_zcl_report_attr_cmd_req(&command);
}
