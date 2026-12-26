idf_component_register(
    SRCS
        "main.cpp"
        "src/button_events.cpp"
    INCLUDE_DIRS "." "include" "src"
    REQUIRES zigbee esp_driver_gpio
)