set(version_module "${CMAKE_CURRENT_LIST_DIR}/../cmake/firmware_version.cmake")

foreach(case IN ITEMS "1.2.3.1;16909057" "1.2.3.2;16909058" "1.2.3.0;16909311" "1.2.4.1;16909313" "255.255.255.254;4294967294")
    list(GET case 0 RGBW_VERSION)
    list(GET case 1 expected)
    include("${version_module}")
    if(NOT ota_file_version EQUAL expected)
        message(FATAL_ERROR "${RGBW_VERSION}: expected ${expected}, got ${ota_file_version}")
    endif()
endforeach()

foreach(version IN ITEMS "1.2.3" "1.02.3.1" "256.0.0.1" "1.2.3.255" "255.255.255.0" "0.0.0.3")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DRGBW_VERSION=${version}" -P "${version_module}"
                    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(result EQUAL 0)
        message(FATAL_ERROR "Invalid version ${version} was accepted")
    endif()
endforeach()
