function(check_info path platform)
    file(READ "${path}" info)
    if(info MATCHES "is_experimental")
        message(FATAL_ERROR "Core metadata must not label the core experimental")
    endif()
    foreach(entry IN ITEMS
            "corename = \"Tetracheilostoma\""
            "supported_extensions = \"py\""
            "display_version = \"${TETRACHEILOSTOMA_VERSION}\""
            "firmware0_path = \"thumby/font3x5.bin\""
            "firmware0_opt = \"true\""
            "firmware1_path = \"thumby/font5x7.bin\""
            "firmware1_opt = \"true\""
            "firmware2_path = \"thumby/font8x8.bin\""
            "firmware2_opt = \"true\"")
        string(FIND "${info}" "${entry}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR "Missing metadata entry: ${entry}")
        endif()
    endforeach()

    if(platform STREQUAL "Linux")
        if(NOT info MATCHES "firmware_count = 3" OR info MATCHES "tetracheilostoma_worker")
            message(FATAL_ERROR "Linux metadata must not require a separate worker")
        endif()
    else()
        foreach(entry IN ITEMS
                "firmware_count = 4"
                "firmware3_path = \"thumby/tetracheilostoma_worker\""
                "firmware3_opt = \"true\"")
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
        "corename = \"Thumbulator\""
        "supported_extensions = \"uf2|py\""
        "firmware1_path = \"thumby/ThumbyFirmware.uf2\""
        "firmware1_opt = \"true\""
        "savestate = \"true\"")
    string(FIND "${firmware_info}" "${entry}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Missing firmware core metadata entry: ${entry}")
    endif()
endforeach()
if(firmware_info MATCHES "is_experimental")
    message(FATAL_ERROR "Firmware core metadata must not label the core experimental")
endif()
if(firmware_info MATCHES "tetracheilostoma_worker|font5x7\\.bin|supported_extensions = \"py\"")
    message(FATAL_ERROR "Firmware core metadata must not contain native core requirements")
endif()
check_info("${INFO}" "${PLATFORM}")
tetracheilostoma_configure_core_info("${SOURCE}" "${TEST_OUTPUT}" "Darwin" "${TETRACHEILOSTOMA_VERSION}")
check_info("${TEST_OUTPUT}" "Darwin")
file(REMOVE "${TEST_OUTPUT}")
