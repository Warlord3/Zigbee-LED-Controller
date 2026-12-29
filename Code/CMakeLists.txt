# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

set(RGBW_VERSION "1.0.0" CACHE STRING "Firmware version")
set(RGBW_DEVELOPMENT_NUMBER 0 CACHE STRING "Development OTA sequence number (0 for a release)")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/firmware_version.cmake")
file(WRITE "${CMAKE_BINARY_DIR}/rgbw_ota_version.txt" "${ota_file_version}\n")
set(PROJECT_VER "${RGBW_VERSION}")
add_compile_definitions(RGBW_VERSION_STRING="${RGBW_VERSION}" RGBW_OTA_FILE_VERSION=${ota_file_version})

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ZigbeeLedController)