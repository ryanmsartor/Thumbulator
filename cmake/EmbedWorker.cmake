if(NOT DEFINED INPUT OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "INPUT and OUTPUT are required")
endif()

string(REPLACE "\\" "\\\\" escaped_input "${INPUT}")
string(REPLACE "\"" "\\\"" escaped_input "${escaped_input}")
file(WRITE "${OUTPUT}"
".section .rodata\n"
".balign 16\n"
".global thumbulator_worker_image_start\n"
".hidden thumbulator_worker_image_start\n"
"thumbulator_worker_image_start:\n"
".incbin \"${escaped_input}\"\n"
".global thumbulator_worker_image_end\n"
".hidden thumbulator_worker_image_end\n"
"thumbulator_worker_image_end:\n"
".section .note.GNU-stack,\"\",%progbits\n")
