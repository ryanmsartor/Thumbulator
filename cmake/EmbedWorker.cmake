if(NOT DEFINED INPUT OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "INPUT and OUTPUT are required")
endif()

string(REPLACE "\\" "\\\\" escaped_input "${INPUT}")
string(REPLACE "\"" "\\\"" escaped_input "${escaped_input}")
file(WRITE "${OUTPUT}"
".section .rodata\n"
".balign 16\n"
".global tetracheilostoma_worker_image_start\n"
".hidden tetracheilostoma_worker_image_start\n"
"tetracheilostoma_worker_image_start:\n"
".incbin \"${escaped_input}\"\n"
".global tetracheilostoma_worker_image_end\n"
".hidden tetracheilostoma_worker_image_end\n"
"tetracheilostoma_worker_image_end:\n"
".section .note.GNU-stack,\"\",%progbits\n")
