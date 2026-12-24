idf_component_register(
    SRCS
        "main.cpp"
       
        "src/button_events.cpp"
        "src/ota_boot_check.cpp"
        "src/rgbw_pwm_encoder.cpp"
        "src/zigbee_app.cpp"
        "src/zigbee_ota.cpp"
    INCLUDE_DIRS "." "include" "src"
    REQUIRES app_update esp_driver_gpio esp_driver_ledc esp_driver_uart esp_timer esp_hw_support nvs_flash esp-zigbee-lib ieee802154
)