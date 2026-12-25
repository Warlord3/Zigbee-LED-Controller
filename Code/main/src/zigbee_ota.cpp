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
    uint32_t total_size = 0;
    uint32_t received_size = 0;
    unsigned last_progress = 0;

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
        ESP_LOGI(kTag, "OTA offered: manufacturer=0x%04x image=0x%04x version=%lu size=%lu bytes; current version=%lu",
                 static_cast<unsigned>(start.manuf_code), static_cast<unsigned>(start.image_type),
                 static_cast<unsigned long>(start.file_version), static_cast<unsigned long>(start.image_size),
                 static_cast<unsigned long>(kOtaFileVersion));
        if (active || applied || start.manuf_code != kOtaManufacturer ||
            start.image_type != kOtaImageType || start.file_version <= kOtaFileVersion)
        {
            ESP_LOGE(kTag, "OTA rejected: transfer already active or image identity/version incompatible");
            return ESP_ERR_INVALID_STATE;
        }

        partition = esp_ota_get_next_update_partition(nullptr);
        if (partition == nullptr)
        {
            ESP_LOGE(kTag, "OTA rejected: no update partition available");
            return ESP_ERR_INVALID_SIZE;
        }
        if (start.image_size <= OtaImage::kPrefixSize ||
            start.image_size - OtaImage::kPrefixSize > partition->size)
        {
            ESP_LOGE(kTag, "OTA rejected: image size %lu does not fit partition size %lu",
                     static_cast<unsigned long>(start.image_size), static_cast<unsigned long>(partition->size));
            return ESP_ERR_INVALID_SIZE;
        }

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
        total_size = start.image_size;
        received_size = 0;
        last_progress = 0;
        ESP_LOGI(kTag, "OTA download started: version=%lu, partition capacity=%lu bytes",
                 static_cast<unsigned long>(target_version), static_cast<unsigned long>(partition->size));
        return ESP_OK;
    }

    esp_err_t receive(const ezb_zcl_ota_upgrade_client_progress_receiving_t &block)
    {
        if (!active || !image || checked)
            return ESP_ERR_INVALID_STATE;
        const uint8_t *payload = nullptr;
        size_t length = 0;
        if (!image->consume(block.file_offset, block.block, block.block_size, payload, length))
        {
            ESP_LOGE(kTag, "OTA block rejected: offset=%lu size=%u expected offset=%lu",
                     static_cast<unsigned long>(block.file_offset), static_cast<unsigned>(block.block_size),
                     static_cast<unsigned long>(received_size));
            return ESP_ERR_INVALID_RESPONSE;
        }
        const esp_err_t err = length == 0 ? ESP_OK : esp_ota_write(handle, payload, length);
        if (err != ESP_OK)
            return err;
        received_size += block.block_size;
        const unsigned progress = static_cast<unsigned>((static_cast<uint64_t>(received_size) * 100) / total_size);
        if (progress / 10 > last_progress / 10)
        {
            ESP_LOGI(kTag, "OTA download: %u%% (%lu/%lu bytes)", progress,
                     static_cast<unsigned long>(received_size), static_cast<unsigned long>(total_size));
            last_progress = progress;
        }
        return ESP_OK;
    }

    const char *phaseName(ezb_zcl_ota_upgrade_progress_t phase)
    {
        switch (phase)
        {
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_START: return "start";
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_RECEIVING: return "receive";
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_CHECK: return "check";
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_APPLY: return "apply";
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH: return "finish";
        case EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT: return "abort";
        default: return "unknown";
        }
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
    const auto &image_info = message->in.image;
    if (image_info.status == EZB_ZCL_OTA_UPGRADE_STATUS_CODE_SUCCESS)
        ESP_LOGI(kTag, "OTA query: image available manufacturer=0x%04x image=0x%04x version=%lu size=%lu bytes",
                 static_cast<unsigned>(image_info.manuf_code), static_cast<unsigned>(image_info.image_type),
                 static_cast<unsigned long>(image_info.file_version), static_cast<unsigned long>(image_info.size));
    else
        ESP_LOGI(kTag, "OTA query response: status=0x%02x", static_cast<unsigned>(image_info.status));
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
        {
            checked = true;
            ESP_LOGI(kTag, "OTA download complete; image header and transfer size verified");
        }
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
        {
            applied = true;
            ESP_LOGI(kTag, "OTA firmware image validated; awaiting finish");
        }
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_FINISH:
        if (!applied)
            err = ESP_ERR_INVALID_STATE;
        else
        {
            err = esp_ota_set_boot_partition(partition);
            if (err == ESP_OK)
            {
                ESP_LOGI(kTag, "OTA version %lu selected; restarting", static_cast<unsigned long>(target_version));
                esp_restart();
            }
        }
        break;
    case EZB_ZCL_OTA_UPGRADE_PROGRESS_ABORT:
        ESP_LOGW(kTag, "OTA aborted at %lu/%lu bytes", static_cast<unsigned long>(received_size),
                 static_cast<unsigned long>(total_size));
        abortTransfer();
        applied = false;
        break;
    default:
        err = ESP_ERR_NOT_SUPPORTED;
        break;
    }
    if (err != ESP_OK)
    {
        ESP_LOGE(kTag, "OTA %s failed: %s", phaseName(message->in.progress), esp_err_to_name(err));
        abortTransfer();
        applied = false;
    }
    message->out.result = err == ESP_OK ? EZB_ZCL_STATUS_SUCCESS : EZB_ZCL_STATUS_ABORT;
}
