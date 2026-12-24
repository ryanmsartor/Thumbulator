function(check_info path platform)
    file(READ "${path}" info)
    foreach(entry IN ITEMS
            "corename = \"Tetracheilostoma (Experimental)\""
            "supported_extensions = \"py\""
            "firmware0_path = \"font5x7.bin\""
            "firmware0_opt = \"true\"")
        string(FIND "${info}" "${entry}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "Missing metadata entry: ${entry}")
        endif()
    endforeach()

    if(platform STREQUAL "Linux")
        if(NOT info MATCHES "firmware_count = 1" OR info MATCHES "thumbulator_native_worker")
            message(FATAL_ERROR "Linux metadata must not require a separate worker")
        endif()
    else()
        foreach(entry IN ITEMS
                "firmware_count = 2"
                "firmware1_path = \"thumbulator/thumbulator_native_worker\""
                "firmware1_opt = \"false\"")
            string(FIND "${info}" "${entry}" found)
            if(found EQUAL -1)
                message(FATAL_ERROR "Missing metadata entry: ${entry}")
            endif()
        endforeach()
    endif()
endfunction()

include("${MODULE}")
file(READ "${FIRMWARE_INFO}" firmware_info)
foreach(entry IN ITEMS
        "corename = \"Thumbulator (Experimental)\""
        "supported_extensions = \"uf2|py\""
        "firmware1_path = \"ThumbyFirmware.uf2\""
        "firmware1_opt = \"true\""
        "savestate = \"false\""
        "is_experimental = \"true\"")
    string(FIND "${firmware_info}" "${entry}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Missing firmware core metadata entry: ${entry}")
    endif()
endforeach()
if(firmware_info MATCHES "thumbulator_native_worker|font5x7\\.bin|supported_extensions = \"py\"")
    message(FATAL_ERROR "Firmware core metadata must not contain native core requirements")
endif()
check_info("${INFO}" "${PLATFORM}")
thumbulator_configure_core_info("${SOURCE}" "${TEST_OUTPUT}" "Darwin")
check_info("${TEST_OUTPUT}" "Darwin")
file(REMOVE "${TEST_OUTPUT}")
