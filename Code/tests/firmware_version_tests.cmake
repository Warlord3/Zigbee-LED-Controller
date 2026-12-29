set(version_module "${CMAKE_CURRENT_LIST_DIR}/../cmake/firmware_version.cmake")

foreach(case IN ITEMS
        "1.2.3-a1b2;1;16909057" "1.2.3-c3d4;2;16909058"
        "1.2.3;0;16909311" "1.2.4-0000;1;16909313"
        "255.255.255-ffff;254;4294967294" "1.0.0;0;16777471")
    list(GET case 0 RGBW_VERSION)
    list(GET case 1 RGBW_DEVELOPMENT_NUMBER)
    list(GET case 2 expected)
    include("${version_module}")
    if(NOT ota_file_version EQUAL expected)
        message(FATAL_ERROR "${RGBW_VERSION}: expected ${expected}, got ${ota_file_version}")
    endif()
endforeach()

foreach(case IN ITEMS
        "1.2.3.0;0" "1.02.3;0" "256.0.0;0" "1.2.3-abc;1"
        "1.2.3-ABCD;1" "1.2.3-abcd;0" "1.2.3;1"
        "1.2.3-abcd;255" "1.2.3-abcd;01" "255.255.255;0" "0.0.0-aaaa;3")
    list(GET case 0 version)
    list(GET case 1 development)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DRGBW_VERSION=${version}"
                    "-DRGBW_DEVELOPMENT_NUMBER=${development}" -P "${version_module}"
                    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(result EQUAL 0)
        message(FATAL_ERROR "Invalid version ${version} with development number ${development} was accepted")
    endif()
endforeach()
