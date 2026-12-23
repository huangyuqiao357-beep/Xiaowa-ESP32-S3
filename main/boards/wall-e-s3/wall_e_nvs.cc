#include "wall_e_nvs.h"

#include <esp_log.h>
#include <esp_partition.h>
#include <nvs_flash.h>

namespace {
constexpr const char* kTag = "WallENvs";
struct ExpectedPartition {
    const char* label;
    esp_partition_type_t type;
    esp_partition_subtype_t subtype;
    uint32_t offset;
    uint32_t size;
    bool readonly;
};

constexpr ExpectedPartition kLayout[] = {
    {"nvs_legacy", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS,
     0x9000, 0x5000, true},
    {"otadata", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA,
     0xE000, 0x2000, false},
    {"phy_init", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_PHY,
     0x10000, 0x1000, false},
    {"nvs", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS,
     0x11000, 0xF000, false},
    {"ota_0", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0,
     0x20000, 0x3F0000, false},
    {"ota_1", ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1,
     0x410000, 0x3F0000, false},
    {"assets", ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
     0x800000, 0x800000, false},
};
}  // namespace

esp_err_t InitializeWallENvs() {
    for (const auto& expected : kLayout) {
        const auto* partition = esp_partition_find_first(expected.type, expected.subtype,
                                                        expected.label);
        if (partition == nullptr || partition->address != expected.offset ||
            partition->size != expected.size || partition->readonly != expected.readonly) {
            ESP_LOGE(kTag, "Unexpected partition layout at %s; refusing NVS initialization",
                     expected.label);
            return ESP_ERR_INVALID_STATE;
        }
    }

    // Metadata inspection above does not initialize or open the legacy archive.
    // Do not retry with erase on any error, and do not import old keys here.
    const esp_err_t result = nvs_flash_init_partition("nvs");
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "Runtime NVS init failed: %s; no erase/recovery retry requested",
                 esp_err_to_name(result));
        return result;
    }
    ESP_LOGI(kTag, "Runtime NVS at 0x11000/60KB; legacy archive remains uninitialized/read-only");
    return ESP_OK;
}
