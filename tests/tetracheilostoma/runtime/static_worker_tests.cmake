execute_process(COMMAND "${READELF}" -l -d "${WORKER}"
                RESULT_VARIABLE result OUTPUT_VARIABLE elf ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Could not inspect worker ELF: ${error}")
endif()
if(elf MATCHES "[(]NEEDED[)]" OR elf MATCHES "INTERP")
    message(FATAL_ERROR "Static worker has a dynamic dependency or interpreter")
endif()
