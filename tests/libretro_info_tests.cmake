function(check_info path platform)
    file(READ "${path}" info)
    foreach(entry IN ITEMS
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
check_info("${INFO}" "${PLATFORM}")
thumbulator_configure_core_info("${SOURCE}" "${TEST_OUTPUT}" "Darwin")
check_info("${TEST_OUTPUT}" "Darwin")
file(REMOVE "${TEST_OUTPUT}")
