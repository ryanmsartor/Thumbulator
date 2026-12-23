file(READ "${INFO}" info)

foreach(entry IN ITEMS
        "firmware0_path = \"font5x7.bin\""
        "firmware0_opt = \"true\"")
    string(FIND "${info}" "${entry}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Missing metadata entry: ${entry}")
    endif()
endforeach()

if(PLATFORM STREQUAL "Linux")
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
