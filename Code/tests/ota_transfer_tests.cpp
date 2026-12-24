#include <cassert>
#include <cstring>

#include "zigbee_ota.hpp"

namespace
{
    unsigned boot_selections = 0;
    unsigned aborts = 0;
    unsigned restarts = 0;
    bool end_succeeds = true;
    esp_partition_t partition{1024};
}

const char *esp_err_to_name(esp_err_t) { return "error"; }
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *) { return &partition; }
esp_err_t esp_ota_begin(const esp_partition_t *, size_t, esp_ota_handle_t *handle) { *handle = 1; return ESP_OK; }
esp_err_t esp_ota_abort(esp_ota_handle_t) { ++aborts; return ESP_OK; }
esp_err_t esp_ota_write(esp_ota_handle_t, const void *, size_t) { return ESP_OK; }
esp_err_t esp_ota_end(esp_ota_handle_t) { return end_succeeds ? ESP_OK : ESP_FAIL; }
esp_err_t esp_ota_set_boot_partition(const esp_partition_t *) { ++boot_selections; return ESP_OK; }
void esp_restart() { ++restarts; }
ezb_zcl_cluster_desc_t ezb_zcl_ota_upgrade_create_cluster_desc(const void *, uint8_t) { return &partition; }
ezb_err_t ezb_zcl_ota_upgrade_cluster_desc_add_attr(ezb_zcl_cluster_desc_t, uint16_t, const void *) { return 0; }
ezb_err_t ezb_af_endpoint_add_cluster_desc(ezb_af_ep_desc_t, ezb_zcl_cluster_desc_t) { return 0; }
esp_err_t esp_zigbee_err_to_esp(ezb_err_t err) { return err; }

int main(int argc, char **argv)
{
    assert(argc == 2);
    uint8_t data[66]{};
    data[0] = 0x1e; data[1] = 0xf1; data[2] = 0xee; data[3] = 0x0b;
    data[5] = 1; data[6] = 56;
    data[10] = 0x34; data[11] = 0x12; data[12] = 1;
    data[14] = 2; data[52] = 66; data[58] = 4;
    ezb_zcl_ota_upgrade_client_progress_message_t message{};
    message.in.progress = EZB_ZCL_OTA_UPGRADE_PROGRESS_START;
    message.in.start = {kOtaManufacturer, kOtaImageType, 2, sizeof(data)};
    zigbee_ota_handle_progress(&message);
    assert(message.out.result == EZB_ZCL_STATUS_SUCCESS);
    message.in.progress = EZB_ZCL_OTA_UPGRADE_PROGRESS_RECEIVING;
    message.in.receiving = {0, sizeof(data), data};
    if (std::strcmp(argv[1], "bad-image") == 0)
        data[0] = 0;
    zigbee_ota_handle_progress(&message);
    if (std::strcmp(argv[1], "bad-image") == 0)
    {
        assert(message.out.result == EZB_ZCL_STATUS_ABORT && aborts == 1 && boot_selections == 0);
        return 0;
    }
    assert(message.out.result == EZB_ZCL_STATUS_SUCCESS);
    message.in.progress = EZB_ZCL_OTA_UPGRADE_PROGRESS_CHECK;
    message.in.check = {kOtaManufacturer, kOtaImageType, 2};
    zigbee_ota_handle_progress(&message);
    assert(message.out.result == EZB_ZCL_STATUS_SUCCESS);
    message.in.progress = EZB_ZCL_OTA_UPGRADE_PROGRESS_APPLY;
    message.in.apply = {kOtaManufacturer, kOtaImageType, 2};
    end_succeeds = std::strcmp(argv[1], "bad-firmware") != 0;
    zigbee_ota_handle_progress(&message);
    assert(boot_selections == 0 && restarts == 0);
    if (!end_succeeds)
    {
        assert(message.out.result == EZB_ZCL_STATUS_ABORT);
        return 0;
    }
    assert(message.out.result == EZB_ZCL_STATUS_SUCCESS);
    message.in.progress = std::strcmp(argv[1], "abort") == 0 ?
        EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT : EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH;
    zigbee_ota_handle_progress(&message);
    assert(message.out.result == EZB_ZCL_STATUS_SUCCESS);
    if (message.in.progress == EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT)
        assert(boot_selections == 0 && restarts == 0);
    else
        assert(boot_selections == 1 && restarts == 1);
}
