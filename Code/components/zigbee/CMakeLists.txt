idf_component_register(
    SRCS "ZigbeeManager.cpp" "EffectsAttributeWriter.cpp" "StateStorage.cpp" "../../main/src/zigbee_ota.cpp" "../../main/src/ota_boot_check.cpp"
    INCLUDE_DIRS "." "../../main/include"
    REQUIRES lighting app_update esp_timer esp_hw_support nvs_flash esp-zigbee-lib ieee802154
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=missing-field-initializers)
