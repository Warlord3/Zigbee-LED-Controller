idf_component_register(
    SRCS "LedDriver.cpp" "rgbw_pwm_encoder.cpp"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_driver_ledc
)
