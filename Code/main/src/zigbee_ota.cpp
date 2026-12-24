#include "zigbee_ota.hpp"

#include <optional>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "ota_image.hpp"

namespace
{
    constexpr char kTag[] = "zigbee-ota";
    std::optional<OtaImage> image;
    const esp_partition_t *partition = nullptr;
    esp_ota_handle_t handle = 0;
    bool active = false;
    bool checked = false;
    bool applied = false;
    uint32_t target_version = 0;

    void abortTransfer()
    {
        if (active)
        {
            const esp_err_t err = esp_ota_abort(handle);
            if (err != ESP_OK)
                ESP_LOGE(kTag, "Failed to abort OTA: %s", esp_err_to_name(err));
        }
        active = false;
        image.reset();
        checked = false;
    }

    esp_err_t start(const ezb_zcl_ota_upgrade_client_progress_start_t &start)
    {
        if (active || applied || start.manuf_code != kOtaManufacturer ||
            start.image_type != kOtaImageType || start.file_version <= kOtaFileVersion)
            return ESP_ERR_INVALID_STATE;

        partition = esp_ota_get_next_update_partition(nullptr);
        if (partition == nullptr || start.image_size <= OtaImage::kPrefixSize ||
            start.image_size - OtaImage::kPrefixSize > partition->size)
            return ESP_ERR_INVALID_SIZE;

        image.emplace(start.manuf_code, start.image_type, start.file_version,
                      start.image_size, partition->size);
        const esp_err_t err = esp_ota_begin(partition, OTA_SIZE_UNKNOWN, &handle);
        if (err != ESP_OK)
        {
            image.reset();
            return err;
        }
        active = true;
        checked = false;
        target_version = start.file_version;
        ESP_LOGI(kTag, "Receiving firmware version %lu", static_cast<unsigned long>(start.file_version));
        return ESP_OK;
    }

    esp_err_t receive(const ezb_zcl_ota_upgrade_client_progress_receiving_t &block)
    {
        if (!active || !image || checked)
            return ESP_ERR_INVALID_STATE;
        const uint8_t *payload = nullptr;
        size_t length = 0;
        if (!image->consume(block.file_offset, block.block, block.block_size, payload, length))
            return ESP_ERR_INVALID_RESPONSE;
        return length == 0 ? ESP_OK : esp_ota_write(handle, payload, length);
    }
}

esp_err_t zigbee_ota_add_cluster(ezb_af_ep_desc_t endpoint)
{
    ezb_zcl_ota_upgrade_cluster_client_config_t config{};
    config.upgrade_server_id = EZB_ZCL_OTA_UPGRADE_UPGRADE_SERVER_ID_DEFAULT_VALUE;
    config.image_upgrade_status = EZB_ZCL_OTA_UPGRADE_IMAGE_UPGRADE_STATUS_DEFAULT_VALUE;
    config.manufacturer_id = kOtaManufacturer;
    config.image_type_id = kOtaImageType;
    const auto cluster = ezb_zcl_ota_upgrade_create_cluster_desc(&config, EZB_ZCL_CLUSTER_CLIENT);
    ESP_RETURN_ON_FALSE(cluster != nullptr, ESP_ERR_NO_MEM, kTag, "Failed to create OTA cluster");
    ESP_RETURN_ON_ERROR(esp_zigbee_err_to_esp(ezb_zcl_ota_upgrade_cluster_desc_add_attr(
                            cluster, EZB_ZCL_ATTR_OTA_UPGRADE_CURRENT_FILE_VERSION_ID, &kOtaFileVersion)),
                        kTag, "Failed to set OTA version");
    return esp_zigbee_err_to_esp(ezb_af_endpoint_add_cluster_desc(endpoint, cluster));
}

void zigbee_ota_handle_query(ezb_zcl_ota_upgrade_query_next_image_rsp_message_t *message)
{
    message->out.result = EZB_ZCL_STATUS_SUCCESS;
}

void zigbee_ota_handle_progress(ezb_zcl_ota_upgrade_client_progress_message_t *message)
{
    esp_err_t err = ESP_OK;
    switch (message->in.progress)
    {
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_START:
        err = start(message->in.start);
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_RECEIVING:
        err = receive(message->in.receiving);
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_CHECK:
        if (!active || !image || !image->complete() ||
            message->in.check.manuf_code != kOtaManufacturer ||
            message->in.check.image_type != kOtaImageType ||
            message->in.check.file_version != target_version)
            err = ESP_ERR_INVALID_SIZE;
        else
            checked = true;
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_APPLY:
        if (!active || !checked ||
            message->in.apply.manuf_code != kOtaManufacturer ||
            message->in.apply.image_type != kOtaImageType ||
            message->in.apply.file_version != target_version)
        {
            err = ESP_ERR_INVALID_STATE;
            break;
        }
        err = esp_ota_end(handle);
        active = false;
        if (err == ESP_OK)
            err = esp_ota_set_boot_partition(partition);
        if (err == ESP_OK)
            applied = true;
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH:
        if (!applied)
            err = ESP_ERR_INVALID_STATE;
        else
            esp_restart();
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT:
        abortTransfer();
        if (applied)
        {
            err = esp_ota_set_boot_partition(esp_ota_get_running_partition());
            if (err == ESP_OK)
                applied = false;
        }
        break;
    default:
        err = ESP_ERR_NOT_SUPPORTED;
        break;
    }
    if (err != ESP_OK)
    {
        ESP_LOGE(kTag, "OTA progress %d failed: %s", message->in.progress, esp_err_to_name(err));
        abortTransfer();
    }
    message->out.result = err == ESP_OK ? EZB_ZCL_STATUS_SUCCESS : EZB_ZCL_STATUS_ABORT;
}

esp_err_t zigbee_ota_confirm_running()
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    const esp_err_t err = esp_ota_get_state_partition(running, &state);
    if (err == ESP_ERR_NOT_FOUND)
        return ESP_OK;
    if (err != ESP_OK)
        return err;
    if (state == ESP_OTA_IMG_PENDING_VERIFY)
        return esp_ota_mark_app_valid_cancel_rollback();
    return ESP_OK;
}
