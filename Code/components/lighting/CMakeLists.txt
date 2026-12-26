idf_component_register(
    SRCS "LightingEngine.cpp" "LightingTask.cpp"
    INCLUDE_DIRS "." "color"
    REQUIRES hardware esp_timer
)
