cmake_minimum_required(VERSION 3.16)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/thumbulator_version.txt" THUMBULATOR_VERSION_FULL
    LIMIT_COUNT 1)
string(STRIP "${THUMBULATOR_VERSION_FULL}" THUMBULATOR_VERSION_FULL)
if(NOT THUMBULATOR_VERSION_FULL MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "thumbulator_version.txt must contain a semantic version such as 1.2.3 or 1.2.3-beta")
endif()
string(REGEX REPLACE "^([0-9]+\\.[0-9]+\\.[0-9]+).*" "\\1"
       THUMBULATOR_PROJECT_VERSION "${THUMBULATOR_VERSION_FULL}")
project(thumbulator VERSION "${THUMBULATOR_PROJECT_VERSION}" LANGUAGES C)

include(CheckIPOSupported)
check_ipo_supported(RESULT THUMBULATOR_IPO_SUPPORTED)
option(THUMBULATOR_ENABLE_IPO "Enable interprocedural optimization for Thumbulator production builds" ON)
function(thumbulator_enable_ipo target)
    if(THUMBULATOR_ENABLE_IPO AND THUMBULATOR_IPO_SUPPORTED)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options("${target}" PRIVATE
            $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fno-semantic-interposition>
            $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fno-plt>)
    endif()
endfunction()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/tetracheilostoma_version.txt" TETRACHEILOSTOMA_VERSION_FULL
    LIMIT_COUNT 1)
string(STRIP "${TETRACHEILOSTOMA_VERSION_FULL}" TETRACHEILOSTOMA_VERSION_FULL)
if(NOT TETRACHEILOSTOMA_VERSION_FULL MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z.-]+)?$")
    message(FATAL_ERROR "tetracheilostoma_version.txt must contain a semantic version such as 1.2.3 or 1.2.3-beta")
endif()

add_library(thumby_shared STATIC src/shared/thumby/framebuffer.c src/shared/thumby/tone.c)
target_include_directories(thumby_shared PUBLIC src/shared/thumby)
target_compile_features(thumby_shared PUBLIC c_std_11)
set_target_properties(thumby_shared PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
thumbulator_enable_ipo(thumby_shared)

option(THUMBULATOR_BUILD_HARDWARE "Build the Thumbulator hardware-emulation model" ON)
option(THUMBULATOR_DIRECT_THREADED "Use direct-threaded Thumb instruction dispatch" ON)
if(THUMBULATOR_BUILD_HARDWARE)
    add_library(thumbulator_core STATIC src/thumbulator/rp2040/rp2040.c src/thumbulator/rp2040/cpu.c src/thumbulator/rp2040/jit.c src/thumbulator/rp2040/jit_memory.c src/thumbulator/rp2040/exception.c src/thumbulator/rp2040/ssi.c src/thumbulator/rp2040/flash.c src/thumbulator/rp2040/divider.c src/thumbulator/rp2040/pio.c src/thumbulator/rp2040/gpio.c src/thumbulator/rp2040/spi.c src/thumbulator/rp2040/timer.c src/thumbulator/rp2040/dma.c src/thumbulator/rp2040/pwm.c src/thumbulator/board/firmware.c src/thumbulator/board/display.c src/thumbulator/board/machine.c src/thumbulator/board/save_state.c src/thumbulator/board/buttons.c src/thumbulator/devices/ssd1306.c)
    target_sources(thumbulator_core PRIVATE
                   src/thumbulator/board/clock_time.c src/thumbulator/board/machine_time.c
                   src/thumbulator/board/machine_budget.c src/thumbulator/rp2040/cpu_timed.c
                   src/thumbulator/rp2040/cpu_budgeted.c)
    target_include_directories(thumbulator_core PUBLIC src/thumbulator/rp2040 src/thumbulator/board src/thumbulator/devices)
    target_compile_features(thumbulator_core PUBLIC c_std_11)
    if(THUMBULATOR_DIRECT_THREADED)
        target_compile_definitions(thumbulator_core PRIVATE THUMBULATOR_DIRECT_THREADED=1)
    endif()
    target_link_libraries(thumbulator_core PUBLIC thumby_shared)
    set_target_properties(thumbulator_core PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
    thumbulator_enable_ipo(thumbulator_core)
endif()

option(TETRACHEILOSTOMA_BUILD_RUNTIME "Build the MicroPython runtime and worker" OFF)
option(TETRACHEILOSTOMA_BUILD_LIBRETRO "Build the Tetracheilostoma libretro core" OFF)
option(TETRACHEILOSTOMA_VM_PROFILE "Enable diagnostic MicroPython opcode and runtime-call counters" OFF)
option(TETRACHEILOSTOMA_ENABLE_IPO
       "Enable interprocedural optimization for Tetracheilostoma production builds" ON)
function(tetracheilostoma_enable_production_optimization target)
    if(TETRACHEILOSTOMA_ENABLE_IPO AND THUMBULATOR_IPO_SUPPORTED)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
        set_property(TARGET "${target}" PROPERTY INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
    endif()
    if(TETRACHEILOSTOMA_ENABLE_IPO AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options("${target}" PRIVATE
            $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fno-semantic-interposition>
            $<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fno-plt>)
    endif()
endfunction()
set(TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE "0" CACHE STRING
    "MicroPython map lookup cache entries; 0 keeps the upstream default")
if(NOT TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE MATCHES "^[0-9]+$")
    message(FATAL_ERROR "TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE must be a nonnegative integer")
endif()
if(TETRACHEILOSTOMA_BUILD_LIBRETRO AND NOT TETRACHEILOSTOMA_BUILD_RUNTIME)
    message(FATAL_ERROR "The Tetracheilostoma core requires TETRACHEILOSTOMA_BUILD_RUNTIME")
endif()
if(TETRACHEILOSTOMA_BUILD_RUNTIME)
    if(NOT UNIX)
        message(FATAL_ERROR "The MicroPython runtime requires a Unix build")
    endif()
    if(CMAKE_CROSSCOMPILING AND NOT TETRACHEILOSTOMA_BUILD_LIBRETRO)
        message(FATAL_ERROR "Cross-compiling the MicroPython runtime is supported only as part of a libretro core build")
    endif()
    find_program(THUMBULATOR_MAKE NAMES gmake make)
    if(NOT THUMBULATOR_MAKE)
        message(FATAL_ERROR "GNU Make is required for the MicroPython development runtime")
    endif()
    find_package(Threads REQUIRED)
    option(TETRACHEILOSTOMA_STATIC_WORKER "Statically link the Linux native worker" OFF)
    if(TETRACHEILOSTOMA_STATIC_WORKER AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "Static native worker linking is supported only on Linux")
    endif()
    set(TETRACHEILOSTOMA_SPRITE_SOURCE "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/thumbySprite.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TETRACHEILOSTOMA_SPRITE_SOURCE}")
    file(READ "${TETRACHEILOSTOMA_SPRITE_SOURCE}" TETRACHEILOSTOMA_SPRITE_CODE)
    string(REPLACE "    @micropython.native\n" "" TETRACHEILOSTOMA_SPRITE_CODE "${TETRACHEILOSTOMA_SPRITE_CODE}")
    string(REPLACE "\\" "\\\\" TETRACHEILOSTOMA_SPRITE_CODE "${TETRACHEILOSTOMA_SPRITE_CODE}")
    string(REPLACE "\"" "\\\"" TETRACHEILOSTOMA_SPRITE_CODE "${TETRACHEILOSTOMA_SPRITE_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" TETRACHEILOSTOMA_SPRITE_CODE "${TETRACHEILOSTOMA_SPRITE_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_sprite_source.h.in"
         "static const char tetracheilostoma_sprite_source[] =\n\"${TETRACHEILOSTOMA_SPRITE_CODE}\";\n")
    configure_file("${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_sprite_source.h.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_sprite_source.h" COPYONLY)
    set(TETRACHEILOSTOMA_SAVES_SOURCE "${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/saves_compat.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TETRACHEILOSTOMA_SAVES_SOURCE}")
    file(READ "${TETRACHEILOSTOMA_SAVES_SOURCE}" TETRACHEILOSTOMA_SAVES_CODE)
    string(REPLACE "\\" "\\\\" TETRACHEILOSTOMA_SAVES_CODE "${TETRACHEILOSTOMA_SAVES_CODE}")
    string(REPLACE "\"" "\\\"" TETRACHEILOSTOMA_SAVES_CODE "${TETRACHEILOSTOMA_SAVES_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" TETRACHEILOSTOMA_SAVES_CODE "${TETRACHEILOSTOMA_SAVES_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_saves_source.h"
         "static const char tetracheilostoma_saves_source[] =\n\"${TETRACHEILOSTOMA_SAVES_CODE}\";\n")
    set(TETRACHEILOSTOMA_SSD1306_SOURCE "${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/ssd1306_compat.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TETRACHEILOSTOMA_SSD1306_SOURCE}")
    file(READ "${TETRACHEILOSTOMA_SSD1306_SOURCE}" TETRACHEILOSTOMA_SSD1306_CODE)
    string(REPLACE "\\" "\\\\" TETRACHEILOSTOMA_SSD1306_CODE "${TETRACHEILOSTOMA_SSD1306_CODE}")
    string(REPLACE "\"" "\\\"" TETRACHEILOSTOMA_SSD1306_CODE "${TETRACHEILOSTOMA_SSD1306_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" TETRACHEILOSTOMA_SSD1306_CODE "${TETRACHEILOSTOMA_SSD1306_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_ssd1306_source.h"
         "static const char tetracheilostoma_ssd1306_source[] =\n\"${TETRACHEILOSTOMA_SSD1306_CODE}\";\n")
    set(TETRACHEILOSTOMA_POLYSYNTH_SOURCE "${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/polysynth_compat.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TETRACHEILOSTOMA_POLYSYNTH_SOURCE}")
    file(READ "${TETRACHEILOSTOMA_POLYSYNTH_SOURCE}" TETRACHEILOSTOMA_POLYSYNTH_CODE)
    string(REPLACE "\\" "\\\\" TETRACHEILOSTOMA_POLYSYNTH_CODE "${TETRACHEILOSTOMA_POLYSYNTH_CODE}")
    string(REPLACE "\"" "\\\"" TETRACHEILOSTOMA_POLYSYNTH_CODE "${TETRACHEILOSTOMA_POLYSYNTH_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" TETRACHEILOSTOMA_POLYSYNTH_CODE "${TETRACHEILOSTOMA_POLYSYNTH_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_polysynth_source.h"
         "static const char tetracheilostoma_polysynth_source[] =\n\"${TETRACHEILOSTOMA_POLYSYNTH_CODE}\";\n")
    if(TETRACHEILOSTOMA_VM_PROFILE)
        set(TETRACHEILOSTOMA_MP_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-native-profile")
        set(TETRACHEILOSTOMA_MP_EXTRA_CFLAGS "-DTETRACHEILOSTOMA_VM_PROFILE=1")
    else()
        set(TETRACHEILOSTOMA_MP_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-native-safe")
        set(TETRACHEILOSTOMA_MP_EXTRA_CFLAGS "")
    endif()
    if(TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE GREATER 0)
        string(APPEND TETRACHEILOSTOMA_MP_EXTRA_CFLAGS
               " -DMICROPY_OPT_MAP_LOOKUP_CACHE_SIZE=${TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE}")
    endif()
    if(TETRACHEILOSTOMA_ENABLE_IPO AND THUMBULATOR_IPO_SUPPORTED AND
       CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND
       CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo|MinSizeRel)$")
        string(APPEND TETRACHEILOSTOMA_MP_EXTRA_CFLAGS
               " -fno-semantic-interposition -fno-plt")
        set(TETRACHEILOSTOMA_MP_EXTRA_LDFLAGS
            "-fno-semantic-interposition -fno-plt")
    else()
        set(TETRACHEILOSTOMA_MP_EXTRA_LDFLAGS "")
    endif()
    set(TETRACHEILOSTOMA_MP_EXE "${TETRACHEILOSTOMA_MP_BUILD}/micropython")
    set(TETRACHEILOSTOMA_MP_LIB "${TETRACHEILOSTOMA_MP_BUILD}/libmicropython.a")
    get_filename_component(TETRACHEILOSTOMA_CC_NAME "${CMAKE_C_COMPILER}" NAME)
    set(TETRACHEILOSTOMA_TOOL_PREFIX "")
    if(TETRACHEILOSTOMA_CC_NAME MATCHES "^(.*-)gcc(-[0-9.]+)?$")
        set(TETRACHEILOSTOMA_TOOL_PREFIX "${CMAKE_MATCH_1}")
    endif()
    add_custom_target(tetracheilostoma_micropython ALL
        COMMAND "${THUMBULATOR_MAKE}" -C "${PROJECT_SOURCE_DIR}/deps/micropython/ports/unix"
                VARIANT=standard "VARIANT_DIR=${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/variant"
                "BUILD=${TETRACHEILOSTOMA_MP_BUILD}" "PROG=${TETRACHEILOSTOMA_MP_EXE}"
                "CC=${CMAKE_C_COMPILER}" "AR=${CMAKE_AR}" FROZEN_MANIFEST=
                "STRIP=${TETRACHEILOSTOMA_TOOL_PREFIX}strip" "SIZE=${TETRACHEILOSTOMA_TOOL_PREFIX}size"
                MICROPY_PY_BTREE=0 MICROPY_PY_FFI=0 MICROPY_PY_USSL=0
                MICROPY_PY_SOCKET=0 MICROPY_PY_TERMIOS=0
                MICROPY_USE_READLINE=0 "USER_C_MODULES=${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/usermods"
                "CFLAGS_EXTRA=-DMICROPY_NLR_SETJMP=1 ${TETRACHEILOSTOMA_MP_EXTRA_CFLAGS} -include ${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/usermods/vm_hook/vm_hook.h"
                "LDFLAGS_EXTRA=${TETRACHEILOSTOMA_MP_EXTRA_LDFLAGS}"
                "CWARN=-Wall -Wextra -Wno-unused-parameter"
                "LIBMICROPYTHON=${TETRACHEILOSTOMA_MP_LIB}" all "${TETRACHEILOSTOMA_MP_LIB}"
        BYPRODUCTS "${TETRACHEILOSTOMA_MP_EXE}" "${TETRACHEILOSTOMA_MP_LIB}"
        VERBATIM)
    add_library(tetracheilostoma_frontend STATIC src/tetracheilostoma/runtime/process_protocol.c src/tetracheilostoma/runtime/process_child.c
                src/tetracheilostoma/runtime/process_transport.c src/tetracheilostoma/runtime/process_session.c src/tetracheilostoma/runtime/replay.c src/tetracheilostoma/runtime/storage_snapshot.c src/tetracheilostoma/runtime/checkpoint.c src/shared/libretro/input.c
                src/tetracheilostoma/libretro/audio_bridge.c src/tetracheilostoma/libretro/audio_state.c src/tetracheilostoma/libretro/process_bridge.c src/tetracheilostoma/libretro/assets.c src/tetracheilostoma/libretro/game_files.c src/tetracheilostoma/runtime/worker_files.c src/tetracheilostoma/runtime/game_storage.c src/tetracheilostoma/runtime/source_compat.c src/tetracheilostoma/runtime/viper_shift_source.c)
    target_include_directories(tetracheilostoma_frontend PUBLIC src/tetracheilostoma/runtime
                               src/tetracheilostoma/libretro src/shared/libretro)
    target_compile_features(tetracheilostoma_frontend PUBLIC c_std_11)
    target_sources(tetracheilostoma_frontend PRIVATE src/shared/libretro/audio_filter.c
                   src/tetracheilostoma/libretro/pacing.c src/tetracheilostoma/libretro/poly_synth.c
                   src/tetracheilostoma/runtime/polysynth_identity.c
                   src/tetracheilostoma/runtime/ssd1306grey_identity.c
                   src/tetracheilostoma/runtime/dualplane_identity.c)
    target_link_libraries(tetracheilostoma_frontend PUBLIC thumby_shared)
    set_target_properties(tetracheilostoma_frontend PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
    tetracheilostoma_enable_production_optimization(tetracheilostoma_frontend)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(tetracheilostoma_frontend PRIVATE src/tetracheilostoma/runtime/worker_image.c)
    endif()
    add_library(tetracheilostoma_runtime STATIC src/tetracheilostoma/runtime/runtime.c src/tetracheilostoma/runtime/guest_registers.c src/tetracheilostoma/runtime/poly_gpio.c src/tetracheilostoma/runtime/viper_compat.c src/tetracheilostoma/runtime/display.c src/tetracheilostoma/runtime/buttons.c src/tetracheilostoma/runtime/audio.c src/tetracheilostoma/runtime/sprite.c src/tetracheilostoma/runtime/saves_compat.c src/tetracheilostoma/runtime/ssd1306_compat.c src/tetracheilostoma/runtime/polysynth_compat.c src/tetracheilostoma/runtime/ssd1306grey_compat.c src/tetracheilostoma/runtime/dualplane_compat.c src/tetracheilostoma/runtime/hardware_compat.c src/tetracheilostoma/runtime/machine_compat.c src/tetracheilostoma/runtime/grayscale_compat.c src/tetracheilostoma/runtime/font_assets.c
                src/tetracheilostoma/runtime/viper_word.c src/tetracheilostoma/runtime/session.c src/tetracheilostoma/runtime/mixer.c src/tetracheilostoma/runtime/link.c src/tetracheilostoma/libretro/thread_bridge.c src/tetracheilostoma/libretro/audio_session.c)
    add_dependencies(tetracheilostoma_runtime tetracheilostoma_micropython)
    target_include_directories(tetracheilostoma_runtime PUBLIC src/tetracheilostoma/runtime
        src/tetracheilostoma/libretro src/shared/libretro PRIVATE
        deps/micropython deps/micropython/ports/unix
        src/tetracheilostoma/runtime/variant "${TETRACHEILOSTOMA_MP_BUILD}" "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(tetracheilostoma_runtime PRIVATE UNIX MICROPY_NLR_SETJMP=1)
    target_compile_features(tetracheilostoma_runtime PUBLIC c_std_11)
    target_link_libraries(tetracheilostoma_runtime PUBLIC tetracheilostoma_frontend "${TETRACHEILOSTOMA_MP_LIB}" Threads::Threads m)
    tetracheilostoma_enable_production_optimization(tetracheilostoma_runtime)
    option(TETRACHEILOSTOMA_SANDBOX_PROBE "Build the isolated in-process stop investigation" OFF)
    if(TETRACHEILOSTOMA_SANDBOX_PROBE)
        add_executable(tetracheilostoma_stop_probe tests/tetracheilostoma/sandbox_probe/stop_probe.c)
        target_link_libraries(tetracheilostoma_stop_probe PRIVATE tetracheilostoma_runtime)
    endif()
    add_executable(tetracheilostoma_worker src/tetracheilostoma/runtime/worker_main.c)
    target_link_libraries(tetracheilostoma_worker PRIVATE tetracheilostoma_runtime)
    tetracheilostoma_enable_production_optimization(tetracheilostoma_worker)
    if(TETRACHEILOSTOMA_VM_PROFILE)
        target_compile_definitions(tetracheilostoma_worker PRIVATE TETRACHEILOSTOMA_VM_PROFILE=1)
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(tetracheilostoma_worker PRIVATE src/tetracheilostoma/runtime/worker_clock.c)
        target_link_options(tetracheilostoma_worker PRIVATE "LINKER:--wrap=clock_gettime" "LINKER:--wrap=nanosleep" "LINKER:--wrap=usleep")
        target_link_options(tetracheilostoma_worker PRIVATE
                            "LINKER:--wrap=mp_thread_create"
                            "LINKER:--wrap=mp_thread_finish")
    endif()
    if(TETRACHEILOSTOMA_STATIC_WORKER)
        target_link_options(tetracheilostoma_worker PRIVATE -static)
    endif()
    if(TETRACHEILOSTOMA_BUILD_LIBRETRO)
        add_library(tetracheilostoma_libretro SHARED src/tetracheilostoma/libretro/core.c
                    src/shared/libretro/options.c)
        add_custom_target(tetracheilostoma_libretro_custom DEPENDS tetracheilostoma_libretro)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            enable_language(ASM)
            set(TETRACHEILOSTOMA_WORKER_IMAGE "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_worker_image.S")
            add_custom_command(OUTPUT "${TETRACHEILOSTOMA_WORKER_IMAGE}"
                COMMAND "${CMAKE_COMMAND}" "-DINPUT=$<TARGET_FILE:tetracheilostoma_worker>"
                        "-DOUTPUT=${TETRACHEILOSTOMA_WORKER_IMAGE}"
                        -P "${PROJECT_SOURCE_DIR}/cmake/EmbedWorker.cmake"
                DEPENDS tetracheilostoma_worker "${PROJECT_SOURCE_DIR}/cmake/EmbedWorker.cmake"
                VERBATIM)
            add_library(tetracheilostoma_worker_image OBJECT "${TETRACHEILOSTOMA_WORKER_IMAGE}")
            target_sources(tetracheilostoma_libretro PRIVATE $<TARGET_OBJECTS:tetracheilostoma_worker_image>)
            target_compile_definitions(tetracheilostoma_libretro PRIVATE THUMBULATOR_EMBEDDED_WORKER=1)
        endif()
        target_link_libraries(tetracheilostoma_libretro PRIVATE tetracheilostoma_frontend)
        set_target_properties(tetracheilostoma_libretro PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
        tetracheilostoma_enable_production_optimization(tetracheilostoma_libretro)
        target_compile_definitions(tetracheilostoma_libretro PRIVATE
                                   TETRACHEILOSTOMA_VERSION="${TETRACHEILOSTOMA_VERSION_FULL}")
        include(cmake/ConfigureCoreInfo.cmake)
        tetracheilostoma_configure_core_info("${PROJECT_SOURCE_DIR}/tetracheilostoma_libretro.info.in"
                                       "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_libretro.info"
                                       "${CMAKE_SYSTEM_NAME}"
                                       "${TETRACHEILOSTOMA_VERSION_FULL}")
    endif()
endif()

option(THUMBULATOR_BUILD_LIBRETRO "Build the Thumbulator libretro core" OFF)
option(THUMBULATOR_LIBRETRO_EXPERIMENTAL "Compatibility alias for THUMBULATOR_BUILD_LIBRETRO" OFF)
if(THUMBULATOR_LIBRETRO_EXPERIMENTAL)
    set(THUMBULATOR_BUILD_LIBRETRO ON)
endif()
if(THUMBULATOR_BUILD_LIBRETRO)
    if(NOT THUMBULATOR_BUILD_HARDWARE)
        message(FATAL_ERROR "The Thumbulator libretro core requires THUMBULATOR_BUILD_HARDWARE")
    endif()
    add_library(thumbulator_libretro SHARED src/thumbulator/libretro/core.c src/thumbulator/libretro/audio.c src/thumbulator/libretro/display_exposure.c src/thumbulator/libretro/image_files.c
                src/thumbulator/libretro/session.c src/thumbulator/libretro/python_game.c
                src/thumbulator/libretro/companions.c src/shared/libretro/input.c src/shared/libretro/options.c
                src/shared/libretro/audio_filter.c
                deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
    target_compile_definitions(thumbulator_libretro PRIVATE THUMBULATOR_LIBRETRO_HARDWARE=1)
    target_include_directories(thumbulator_libretro PRIVATE src/thumbulator/libretro src/shared/libretro
                               deps/micropython/lib/littlefs)
    target_link_libraries(thumbulator_libretro PRIVATE thumbulator_core)
    set_target_properties(thumbulator_libretro PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
    thumbulator_enable_ipo(thumbulator_libretro)
    target_compile_definitions(thumbulator_libretro PRIVATE
                               THUMBULATOR_VERSION="${THUMBULATOR_VERSION_FULL}")
    configure_file("${PROJECT_SOURCE_DIR}/thumbulator_libretro.info.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_libretro.info" @ONLY)
endif()

option(THUMBULATOR_DIAGNOSTIC_LIBRETRO "Build a separate Thumbulator performance diagnostic libretro core" OFF)
if(THUMBULATOR_DIAGNOSTIC_LIBRETRO)
    if(NOT THUMBULATOR_BUILD_HARDWARE)
        message(FATAL_ERROR "The Thumbulator diagnostic core requires THUMBULATOR_BUILD_HARDWARE")
    endif()
    add_library(thumbulator_diagnostic_core STATIC src/thumbulator/rp2040/rp2040.c src/thumbulator/rp2040/cpu.c src/thumbulator/rp2040/jit.c src/thumbulator/rp2040/jit_memory.c src/thumbulator/rp2040/exception.c src/thumbulator/rp2040/ssi.c src/thumbulator/rp2040/flash.c src/thumbulator/rp2040/divider.c src/thumbulator/rp2040/pio.c src/thumbulator/rp2040/gpio.c src/thumbulator/rp2040/spi.c src/thumbulator/rp2040/timer.c src/thumbulator/rp2040/dma.c src/thumbulator/rp2040/pwm.c src/thumbulator/board/firmware.c src/thumbulator/board/display.c src/thumbulator/board/machine.c src/thumbulator/board/save_state.c src/thumbulator/board/buttons.c src/thumbulator/devices/ssd1306.c)
    target_sources(thumbulator_diagnostic_core PRIVATE
                   src/thumbulator/board/clock_time.c src/thumbulator/board/machine_time.c
                   src/thumbulator/board/machine_budget.c src/thumbulator/rp2040/cpu_timed.c
                   src/thumbulator/rp2040/cpu_budgeted.c)
    target_include_directories(thumbulator_diagnostic_core PUBLIC src/thumbulator/rp2040 src/thumbulator/board src/thumbulator/devices)
    target_compile_features(thumbulator_diagnostic_core PUBLIC c_std_11)
    target_compile_definitions(thumbulator_diagnostic_core PRIVATE THUMBULATOR_PERFORMANCE_DIAGNOSTICS=1)
    if(THUMBULATOR_DIRECT_THREADED)
        target_compile_definitions(thumbulator_diagnostic_core PRIVATE
                                   THUMBULATOR_DIRECT_THREADED=1)
    endif()
    target_link_libraries(thumbulator_diagnostic_core PUBLIC thumby_shared)
    set_target_properties(thumbulator_diagnostic_core PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

    add_library(thumbulator_diagnostic_libretro SHARED src/thumbulator/libretro/core.c src/thumbulator/libretro/audio.c src/thumbulator/libretro/display_exposure.c src/thumbulator/libretro/image_files.c
                src/thumbulator/libretro/session.c src/thumbulator/libretro/python_game.c
                src/thumbulator/libretro/companions.c src/shared/libretro/input.c src/shared/libretro/options.c
                src/shared/libretro/audio_filter.c
                deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
    target_compile_definitions(thumbulator_diagnostic_libretro PRIVATE
                               THUMBULATOR_LIBRETRO_HARDWARE=1
                               THUMBULATOR_PERFORMANCE_DIAGNOSTICS=1
                               THUMBULATOR_VERSION="${THUMBULATOR_VERSION_FULL}")
    target_include_directories(thumbulator_diagnostic_libretro PRIVATE src/thumbulator/libretro src/shared/libretro
                               deps/micropython/lib/littlefs)
    target_link_libraries(thumbulator_diagnostic_libretro PRIVATE thumbulator_diagnostic_core)
    set_target_properties(thumbulator_diagnostic_libretro PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)

    configure_file("${PROJECT_SOURCE_DIR}/thumbulator_libretro.info.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_diagnostic_libretro.info" @ONLY)
    file(READ "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_diagnostic_libretro.info" THUMBULATOR_DIAGNOSTIC_INFO)
    string(REPLACE "display_name = \"Thumby (Thumbulator)\""
                   "display_name = \"Thumby (Thumbulator, Diagnostic)\""
                   THUMBULATOR_DIAGNOSTIC_INFO "${THUMBULATOR_DIAGNOSTIC_INFO}")
    string(REPLACE "corename = \"Thumbulator\""
                   "corename = \"Thumbulator (Diagnostic)\""
                   THUMBULATOR_DIAGNOSTIC_INFO "${THUMBULATOR_DIAGNOSTIC_INFO}")
    string(REPLACE "Thumby hardware core." "Diagnostic Thumbulator hardware core." THUMBULATOR_DIAGNOSTIC_INFO "${THUMBULATOR_DIAGNOSTIC_INFO}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_diagnostic_libretro.info" "${THUMBULATOR_DIAGNOSTIC_INFO}")
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME corpus_matrix_driver
             COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/shared/libretro/corpus_matrix_tests.py")
    add_test(NAME thumbulator_h700_benchmark_driver
             COMMAND "${Python3_EXECUTABLE}"
                     "${PROJECT_SOURCE_DIR}/tools/benchmark-thumbulator-h700.py"
                     --help)
    add_test(NAME thumbulator_release_package
             COMMAND "${Python3_EXECUTABLE}"
                     "${PROJECT_SOURCE_DIR}/tests/thumbulator/package_release_tests.py")
    if(THUMBULATOR_BUILD_LIBRETRO)
        add_test(NAME thumbulator_release_metadata
             COMMAND "${Python3_EXECUTABLE}"
                     "${PROJECT_SOURCE_DIR}/tests/thumbulator/release_metadata_tests.py"
                     "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_libretro.info")
    endif()
    add_executable(tone_tests tests/shared/tone_tests.c)
    target_link_libraries(tone_tests PRIVATE thumby_shared)
    add_test(NAME tone_unit COMMAND tone_tests)
    add_executable(audio_filter_tests tests/shared/libretro/audio_filter_tests.c src/shared/libretro/audio_filter.c)
    target_include_directories(audio_filter_tests PRIVATE src/shared/libretro)
    add_test(NAME audio_filter_unit COMMAND audio_filter_tests)
    add_executable(framebuffer_tests tests/shared/framebuffer_tests.c)
    target_link_libraries(framebuffer_tests PRIVATE thumby_shared)
    add_test(NAME framebuffer_unit COMMAND framebuffer_tests)
    add_executable(libretro_input_tests tests/shared/libretro/input_tests.c src/shared/libretro/input.c)
    target_include_directories(libretro_input_tests PRIVATE src/shared/libretro)
    target_link_libraries(libretro_input_tests PRIVATE thumby_shared)
    add_test(NAME libretro_input COMMAND libretro_input_tests)
    add_executable(libretro_options_tests tests/shared/libretro/options_tests.c src/shared/libretro/options.c)
    target_include_directories(libretro_options_tests PRIVATE src/shared/libretro)
    target_compile_definitions(libretro_options_tests PRIVATE THUMBULATOR_LIBRETRO_HARDWARE=1)
    add_test(NAME libretro_options COMMAND libretro_options_tests)
    if(THUMBULATOR_BUILD_HARDWARE)
        if(THUMBULATOR_BUILD_LIBRETRO)
            add_executable(display_exposure_tests tests/thumbulator/libretro/display_exposure_tests.c
                           src/thumbulator/libretro/display_exposure.c)
            target_include_directories(display_exposure_tests PRIVATE src/thumbulator/libretro)
            target_link_libraries(display_exposure_tests PRIVATE thumbulator_core)
            add_test(NAME display_exposure COMMAND display_exposure_tests)
        endif()
        add_executable(pwm_tests tests/thumbulator/pwm_tests.c)
        target_link_libraries(pwm_tests PRIVATE thumbulator_core)
        add_test(NAME pwm_unit COMMAND pwm_tests)
        add_executable(rp2040_tests tests/thumbulator/rp2040_tests.c)
        target_link_libraries(rp2040_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_unit COMMAND rp2040_tests)
        add_executable(rp2040_dispatch_tests tests/thumbulator/rp2040/dispatch_tests.c)
        target_link_libraries(rp2040_dispatch_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_dispatch COMMAND rp2040_dispatch_tests)
        add_executable(rp2040_jit_tests tests/thumbulator/jit_tests.c)
        target_link_libraries(rp2040_jit_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_jit COMMAND rp2040_jit_tests)
        add_executable(rp2040_jit_arm32_tests tests/thumbulator/jit_arm32_tests.c)
        target_link_libraries(rp2040_jit_arm32_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_jit_arm32 COMMAND rp2040_jit_arm32_tests)
        add_executable(thumbulator_jit_benchmark tests/thumbulator/jit_benchmark.c)
        target_link_libraries(thumbulator_jit_benchmark PRIVATE thumbulator_core)
        add_test(NAME rp2040_editor_flash COMMAND rp2040_tests editor-flash)
        add_test(NAME rp2040_reset COMMAND rp2040_tests reset)
        add_test(NAME rp2040_save_state COMMAND rp2040_tests save-state)
        add_test(NAME rp2040_profile COMMAND rp2040_tests profile)
        add_executable(rp2040_xosc_tests tests/thumbulator/rp2040/xosc_tests.c)
        target_link_libraries(rp2040_xosc_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_xosc COMMAND rp2040_xosc_tests)
        add_executable(rp2040_pll_tests tests/thumbulator/rp2040/pll_tests.c)
        target_link_libraries(rp2040_pll_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_pll COMMAND rp2040_pll_tests)
        add_executable(rp2040_clock_tests tests/thumbulator/rp2040/clock_tests.c)
        target_link_libraries(rp2040_clock_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_clock COMMAND rp2040_clock_tests)
        add_executable(rp2040_clock_timing_tests tests/thumbulator/rp2040/clock_timing_tests.c)
        target_link_libraries(rp2040_clock_timing_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_clock_timing COMMAND rp2040_clock_timing_tests)
        add_executable(rp2040_machine_time_tests tests/thumbulator/rp2040/machine_time_tests.c)
        target_link_libraries(rp2040_machine_time_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_machine_time COMMAND rp2040_machine_time_tests)
        add_executable(rp2040_budget_cycles_tests tests/thumbulator/rp2040/budget_cycles_tests.c)
        target_link_libraries(rp2040_budget_cycles_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_budget_cycles COMMAND rp2040_budget_cycles_tests)
        add_executable(rp2040_rtc_tests tests/thumbulator/rp2040/rtc_tests.c)
        target_link_libraries(rp2040_rtc_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_rtc COMMAND rp2040_rtc_tests)
        add_executable(rp2040_rosc_tests tests/thumbulator/rp2040/rosc_tests.c)
        target_link_libraries(rp2040_rosc_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_rosc COMMAND rp2040_rosc_tests)
        add_executable(rp2040_usb_tests tests/thumbulator/rp2040/usb_tests.c)
        target_link_libraries(rp2040_usb_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_usb COMMAND rp2040_usb_tests)
        add_executable(rp2040_flash_tests tests/thumbulator/rp2040/flash_tests.c)
        target_link_libraries(rp2040_flash_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_flash COMMAND rp2040_flash_tests)
        add_executable(rp2040_reserved_slot_tests tests/thumbulator/rp2040/reserved_slot_tests.c)
        target_link_libraries(rp2040_reserved_slot_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_reserved_slots COMMAND rp2040_reserved_slot_tests)
        if(THUMBULATOR_DIAGNOSTIC_LIBRETRO)
            add_executable(thumbulator_interpreter_benchmark tests/thumbulator/performance_tests.c)
            target_link_libraries(thumbulator_interpreter_benchmark PRIVATE thumbulator_core)
            add_test(NAME thumbulator_interpreter COMMAND thumbulator_interpreter_benchmark)
            set_tests_properties(thumbulator_interpreter PROPERTIES TIMEOUT 10)
            add_executable(thumbulator_performance_tests tests/thumbulator/performance_tests.c)
            target_compile_definitions(thumbulator_performance_tests PRIVATE THUMBULATOR_PERFORMANCE_DIAGNOSTICS=1)
            target_link_libraries(thumbulator_performance_tests PRIVATE thumbulator_diagnostic_core)
            add_test(NAME thumbulator_performance COMMAND thumbulator_performance_tests)
            set_tests_properties(thumbulator_performance PROPERTIES TIMEOUT 10)
            add_executable(rp2040_diagnostic_tests tests/thumbulator/rp2040_tests.c)
            target_compile_definitions(rp2040_diagnostic_tests PRIVATE THUMBULATOR_PERFORMANCE_DIAGNOSTICS=1)
            target_link_libraries(rp2040_diagnostic_tests PRIVATE thumbulator_diagnostic_core)
            add_test(NAME rp2040_diagnostic_reset COMMAND rp2040_diagnostic_tests reset)
            add_test(NAME rp2040_diagnostic_save_state COMMAND rp2040_diagnostic_tests save-state)
            add_test(NAME rp2040_diagnostic_profile COMMAND rp2040_diagnostic_tests profile)
        endif()
        add_executable(multicore_tests tests/thumbulator/multicore_tests.c)
        target_link_libraries(multicore_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_multicore COMMAND multicore_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin")
        add_test(NAME rp2040_bootrom
                 COMMAND rp2040_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2"
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/TClogo.bin"
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyLogo.bin"
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin")
    endif()
    if(THUMBULATOR_BUILD_LIBRETRO)
        add_executable(firmware_audio_tests tests/thumbulator/libretro/audio_tests.c src/thumbulator/libretro/audio.c)
        target_include_directories(firmware_audio_tests PRIVATE src/thumbulator/libretro)
        target_link_libraries(firmware_audio_tests PRIVATE thumbulator_core)
        add_test(NAME firmware_audio COMMAND firmware_audio_tests)
        add_executable(firmware_libretro_tests tests/thumbulator/libretro/core_tests.c)
        target_include_directories(firmware_libretro_tests PRIVATE src/shared/libretro)
        target_compile_definitions(firmware_libretro_tests PRIVATE
                                   THUMBULATOR_TEST_VERSION="${THUMBULATOR_VERSION_FULL}")
        target_link_libraries(firmware_libretro_tests PRIVATE thumbulator_libretro)
        add_test(NAME firmware_libretro COMMAND firmware_libretro_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/TClogo.bin"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin")
        option(THUMBULATOR_VIPER_REFERENCE_TESTS "Enable RP2040 Viper reference tests" OFF)
        if(THUMBULATOR_VIPER_REFERENCE_TESTS)
            add_executable(thumbulator_viper_reference_tests tests/thumbulator/libretro/viper_reference_tests.c)
            target_include_directories(thumbulator_viper_reference_tests PRIVATE src/shared/libretro)
            target_link_libraries(thumbulator_viper_reference_tests PRIVATE thumbulator_libretro)
            add_test(NAME thumbulator_viper_reference COMMAND thumbulator_viper_reference_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor")
            set_tests_properties(thumbulator_viper_reference PROPERTIES TIMEOUT 120)
        endif()
        set(THUMBULATOR_DEMORT_SOURCE "" CACHE FILEPATH "Optional local DemoRT source for firmware reference testing")
        if(THUMBULATOR_DEMORT_SOURCE)
            add_executable(thumbulator_raytrace_reference_tests tests/thumbulator/libretro/raytrace_reference_tests.c)
            target_include_directories(thumbulator_raytrace_reference_tests PRIVATE src/shared/libretro)
            target_link_libraries(thumbulator_raytrace_reference_tests PRIVATE thumbulator_libretro)
            add_test(NAME thumbulator_raytrace_reference COMMAND thumbulator_raytrace_reference_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_DEMORT_SOURCE}")
            set_tests_properties(thumbulator_raytrace_reference PROPERTIES TIMEOUT 120)
        endif()
        set(THUMBULATOR_THEXECUTOR_SOURCE "" CACHE FILEPATH "Optional local Thexecutor source for compatibility testing")
        if(THUMBULATOR_THEXECUTOR_SOURCE)
            add_executable(thumbulator_thexecutor_tests tests/thumbulator/libretro/thexecutor_tests.c)
            target_include_directories(thumbulator_thexecutor_tests PRIVATE src/shared/libretro)
            target_link_libraries(thumbulator_thexecutor_tests PRIVATE thumbulator_libretro)
            add_test(NAME thumbulator_thexecutor COMMAND thumbulator_thexecutor_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_THEXECUTOR_SOURCE}")
            set_tests_properties(thumbulator_thexecutor PROPERTIES TIMEOUT 120)
        endif()
        add_executable(firmware_files_tests tests/thumbulator/libretro/image_files_tests.c src/thumbulator/libretro/image_files.c)
        target_include_directories(firmware_files_tests PRIVATE src/thumbulator/libretro src/thumbulator/rp2040)
        add_test(NAME firmware_files COMMAND firmware_files_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                 "${PROJECT_SOURCE_DIR}/thumbulator_libretro.info"
                 "${PROJECT_SOURCE_DIR}/tests/thumbulator/rp2040_tests.c"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
        add_executable(firmware_session_tests tests/thumbulator/libretro/session_tests.c
                       src/thumbulator/libretro/image_files.c src/thumbulator/libretro/session.c
                       src/thumbulator/libretro/python_game.c src/thumbulator/libretro/companions.c
                       deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
        target_include_directories(firmware_session_tests PRIVATE src/thumbulator/libretro deps/micropython/lib/littlefs)
        target_link_libraries(firmware_session_tests PRIVATE thumbulator_core)
        add_test(NAME firmware_session COMMAND firmware_session_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
        add_executable(firmware_timed_tests tests/thumbulator/libretro/timed_firmware_tests.c
                       src/thumbulator/libretro/audio.c src/thumbulator/libretro/image_files.c src/thumbulator/libretro/session.c
                       src/thumbulator/libretro/python_game.c src/thumbulator/libretro/companions.c
                       deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
        target_include_directories(firmware_timed_tests PRIVATE src/thumbulator/libretro deps/micropython/lib/littlefs)
        target_link_libraries(firmware_timed_tests PRIVATE thumbulator_core)
        add_test(NAME firmware_timed COMMAND firmware_timed_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
        set_tests_properties(firmware_timed PROPERTIES TIMEOUT 120)
        if(UNIX)
            add_executable(thumbulator_frame_benchmark tests/thumbulator/libretro/frame_benchmark.c)
            target_include_directories(thumbulator_frame_benchmark PRIVATE src/shared/libretro)
            target_link_libraries(thumbulator_frame_benchmark PRIVATE thumbulator_libretro)
            add_executable(thumbulator_cpu_benchmark tests/shared/libretro/corpus_benchmark.c)
            target_include_directories(thumbulator_cpu_benchmark PRIVATE src/shared/libretro)
            target_link_libraries(thumbulator_cpu_benchmark PRIVATE thumbulator_libretro)
            add_executable(firmware_companion_tests tests/thumbulator/libretro/companions_tests.c
                           src/thumbulator/libretro/companions.c
                           deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
            target_include_directories(firmware_companion_tests PRIVATE src/thumbulator/libretro deps/micropython/lib/littlefs)
            add_test(NAME firmware_companions COMMAND firmware_companion_tests)
            add_executable(firmware_frame_tests tests/thumbulator/libretro/frame_tests.c)
            target_include_directories(firmware_frame_tests PRIVATE src/shared/libretro)
            target_link_libraries(firmware_frame_tests PRIVATE thumbulator_libretro)
            add_test(NAME firmware_frame COMMAND firmware_frame_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
        endif()
        set(THUMBULATOR_FIRMWARE_1NVADER_SOURCE "" CACHE FILEPATH
            "Optional local 1nvader source for firmware compatibility testing")
        set(THUMBULATOR_FIRMWARE_FIFTEEN_SOURCE "" CACHE FILEPATH
            "Optional local Fifteen source for firmware compatibility testing")
        set(THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE "" CACHE FILEPATH
            "Optional local TinyBlocks source for firmware compatibility testing")
        set(THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE "" CACHE FILEPATH
            "Optional local Thumbdoku source for firmware grayscale testing")
        set(THUMBULATOR_FIRMWARE_JOURNEY3DG_SOURCE "" CACHE FILEPATH
            "Optional local Journey3Dg source for firmware compatibility testing")
        if(THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE)
            add_executable(firmware_grayscale_game_tests tests/thumbulator/libretro/grayscale_game_tests.c)
            target_include_directories(firmware_grayscale_game_tests PRIVATE src/shared/libretro)
            target_link_libraries(firmware_grayscale_game_tests PRIVATE thumbulator_libretro)
            add_test(NAME firmware_thumbdoku_grayscale COMMAND firmware_grayscale_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE}")
            add_test(NAME firmware_thumbdoku_grayscale_jit COMMAND firmware_grayscale_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE}" "JIT")
            set_tests_properties(firmware_thumbdoku_grayscale firmware_thumbdoku_grayscale_jit
                                 PROPERTIES TIMEOUT 300)
        endif()
        if(THUMBULATOR_FIRMWARE_1NVADER_SOURCE OR THUMBULATOR_FIRMWARE_FIFTEEN_SOURCE OR
           THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE)
            add_executable(firmware_game_tests tests/thumbulator/libretro/game_tests.c)
            target_include_directories(firmware_game_tests PRIVATE src/shared/libretro)
            target_link_libraries(firmware_game_tests PRIVATE thumbulator_libretro)
        endif()
        if(THUMBULATOR_FIRMWARE_1NVADER_SOURCE)
            add_test(NAME firmware_1nvader_game COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_1NVADER_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin" 1nvader)
            set_tests_properties(firmware_1nvader_game PROPERTIES TIMEOUT 120)
        endif()
        if(THUMBULATOR_FIRMWARE_FIFTEEN_SOURCE)
            add_test(NAME firmware_fifteen_game COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_FIFTEEN_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin" fifteen)
            set_tests_properties(firmware_fifteen_game PROPERTIES TIMEOUT 120)
        endif()
        if(THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE)
            add_test(NAME firmware_timed_tinyblocks_budgeted COMMAND firmware_timed_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin")
            set_tests_properties(firmware_timed_tinyblocks_budgeted PROPERTIES TIMEOUT 180)
            add_test(NAME firmware_timed_tinyblocks_budgeted_jit_selected COMMAND firmware_timed_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin" JIT)
            set_tests_properties(firmware_timed_tinyblocks_budgeted_jit_selected
                                 PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77)
            add_test(NAME firmware_tinyblocks_game COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin" tinyblocks)
            set_tests_properties(firmware_tinyblocks_game PROPERTIES TIMEOUT 300)
            add_test(NAME firmware_tinyblocks_latency_interpreter COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin"
                     tinyblocks Interpreter latency)
            add_test(NAME firmware_tinyblocks_latency_jit COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin"
                     tinyblocks "JIT" latency)
            set_tests_properties(firmware_tinyblocks_latency_interpreter firmware_tinyblocks_latency_jit
                                 PROPERTIES TIMEOUT 300)
        endif()
        if(THUMBULATOR_FIRMWARE_JOURNEY3DG_SOURCE)
            add_executable(firmware_journey3dg_tests tests/thumbulator/libretro/journey3dg_tests.c)
            target_include_directories(firmware_journey3dg_tests PRIVATE src/shared/libretro)
            target_link_libraries(firmware_journey3dg_tests PRIVATE thumbulator_libretro)
            add_test(NAME firmware_journey3dg COMMAND firmware_journey3dg_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_JOURNEY3DG_SOURCE}")
            add_test(NAME firmware_journey3dg_jit COMMAND firmware_journey3dg_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_JOURNEY3DG_SOURCE}" "JIT")
            set_tests_properties(firmware_journey3dg firmware_journey3dg_jit PROPERTIES TIMEOUT 300)
        endif()
    endif()
    if(TETRACHEILOSTOMA_BUILD_RUNTIME)
        option(TETRACHEILOSTOMA_CHECKPOINT_PROTOTYPE "Build the isolated MicroPython suspension experiment" OFF)
        if(TETRACHEILOSTOMA_CHECKPOINT_PROTOTYPE)
            set(TETRACHEILOSTOMA_PROBE_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-checkpoint-probe")
            set(TETRACHEILOSTOMA_PROBE_LIB "${TETRACHEILOSTOMA_PROBE_BUILD}/libmicropython.a")
            set(TETRACHEILOSTOMA_PROBE_HOOK "${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/checkpoint_vm/usermods/probe/probe.h")
            add_custom_target(micropython_checkpoint_probe
                COMMAND "${THUMBULATOR_MAKE}" -C "${PROJECT_SOURCE_DIR}/deps/micropython/ports/unix"
                        VARIANT=standard "VARIANT_DIR=${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/checkpoint_vm/variant"
                        "BUILD=${TETRACHEILOSTOMA_PROBE_BUILD}" "PROG=${TETRACHEILOSTOMA_PROBE_BUILD}/micropython"
                        "CC=${CMAKE_C_COMPILER}" "AR=${CMAKE_AR}" FROZEN_MANIFEST=
                        MICROPY_PY_BTREE=0 MICROPY_PY_FFI=0 MICROPY_PY_USSL=0
                        MICROPY_PY_SOCKET=0 MICROPY_PY_THREAD=0 MICROPY_PY_TERMIOS=0
                        MICROPY_USE_READLINE=0 "USER_C_MODULES=${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/checkpoint_vm/usermods"
                        "CFLAGS_EXTRA=-DMICROPY_NLR_SETJMP=1 -DMICROPY_STACKLESS=1 -DMICROPY_STACKLESS_STRICT=1 -include ${TETRACHEILOSTOMA_PROBE_HOOK}"
                        "CWARN=-Wall -Wextra -Wno-unused-parameter"
                        "LIBMICROPYTHON=${TETRACHEILOSTOMA_PROBE_LIB}" "${TETRACHEILOSTOMA_PROBE_LIB}"
                BYPRODUCTS "${TETRACHEILOSTOMA_PROBE_LIB}"
                VERBATIM)
            add_executable(checkpoint_suspension_tests tests/tetracheilostoma/checkpoint_vm/suspension_tests.c
                           src/tetracheilostoma/runtime/display.c src/tetracheilostoma/runtime/buttons.c src/tetracheilostoma/runtime/usermods/vm_hook/vm_hook.c)
            add_dependencies(checkpoint_suspension_tests micropython_checkpoint_probe)
            target_include_directories(checkpoint_suspension_tests PRIVATE
                tests/tetracheilostoma/checkpoint_vm/usermods/probe src/tetracheilostoma/runtime
                deps/micropython deps/micropython/ports/unix
                tests/tetracheilostoma/checkpoint_vm/variant "${TETRACHEILOSTOMA_PROBE_BUILD}")
            target_compile_definitions(checkpoint_suspension_tests PRIVATE UNIX MICROPY_NLR_SETJMP=1
                                       MICROPY_STACKLESS=1 MICROPY_STACKLESS_STRICT=1)
            target_compile_features(checkpoint_suspension_tests PRIVATE c_std_11)
            target_link_libraries(checkpoint_suspension_tests PRIVATE thumby_shared
                                  "${TETRACHEILOSTOMA_PROBE_LIB}" Threads::Threads m)
            add_test(NAME checkpoint_suspension COMMAND checkpoint_suspension_tests)
            set_tests_properties(checkpoint_suspension PROPERTIES TIMEOUT 10)
        endif()
        if(TETRACHEILOSTOMA_BUILD_LIBRETRO)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_executable(tetracheilostoma_frame_benchmark tests/shared/libretro/corpus_benchmark.c)
                target_include_directories(tetracheilostoma_frame_benchmark PRIVATE src/shared/libretro)
                target_compile_definitions(tetracheilostoma_frame_benchmark PRIVATE TETRACHEILOSTOMA_CORPUS_BENCHMARK=1)
                target_link_libraries(tetracheilostoma_frame_benchmark PRIVATE tetracheilostoma_libretro)
                add_executable(tetracheilostoma_wall_benchmark tests/shared/libretro/corpus_benchmark.c)
                target_include_directories(tetracheilostoma_wall_benchmark PRIVATE src/shared/libretro)
                target_compile_definitions(tetracheilostoma_wall_benchmark PRIVATE
                                           TETRACHEILOSTOMA_WALL_BENCHMARK=1)
                target_link_libraries(tetracheilostoma_wall_benchmark PRIVATE tetracheilostoma_libretro)
                add_test(NAME tetracheilostoma_corpus_cpu
                         COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/libretro/corpus_cpu_tests.py"
                                 $<TARGET_FILE:tetracheilostoma_frame_benchmark> "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor")
                set_tests_properties(tetracheilostoma_corpus_cpu PROPERTIES TIMEOUT 30)
            endif()
            add_executable(tetracheilostoma_libretro_tests tests/tetracheilostoma/libretro/core_tests.c)
            target_link_libraries(tetracheilostoma_libretro_tests PRIVATE tetracheilostoma_libretro)
            target_include_directories(tetracheilostoma_libretro_tests PRIVATE src/shared/libretro)
            target_compile_definitions(tetracheilostoma_libretro_tests PRIVATE
                                       TETRACHEILOSTOMA_TEST_VERSION="${TETRACHEILOSTOMA_VERSION_FULL}")
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_compile_definitions(tetracheilostoma_libretro_tests PRIVATE THUMBULATOR_EMBEDDED_WORKER=1)
            endif()
            add_test(NAME tetracheilostoma_libretro COMMAND tetracheilostoma_libretro_tests $<TARGET_FILE:tetracheilostoma_worker>)
            set_tests_properties(tetracheilostoma_libretro PROPERTIES TIMEOUT 10)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_executable(tetracheilostoma_pacing_tests tests/tetracheilostoma/libretro/pacing_tests.c
                               src/tetracheilostoma/libretro/pacing.c)
                target_link_libraries(tetracheilostoma_pacing_tests PRIVATE tetracheilostoma_libretro)
                target_include_directories(tetracheilostoma_pacing_tests PRIVATE src/shared/libretro src/tetracheilostoma/runtime)
                add_test(NAME tetracheilostoma_pacing COMMAND tetracheilostoma_pacing_tests $<TARGET_FILE:tetracheilostoma_worker>)
                set_tests_properties(tetracheilostoma_pacing PROPERTIES TIMEOUT 20)
            endif()
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_executable(tetracheilostoma_emulator_marker_tests tests/tetracheilostoma/libretro/emulator_marker_tests.c)
                target_link_libraries(tetracheilostoma_emulator_marker_tests PRIVATE tetracheilostoma_libretro)
                target_include_directories(tetracheilostoma_emulator_marker_tests PRIVATE src/shared/libretro)
                add_test(NAME tetracheilostoma_emulator_marker COMMAND tetracheilostoma_emulator_marker_tests)
                set_tests_properties(tetracheilostoma_emulator_marker PROPERTIES TIMEOUT 15)
            endif()
            add_executable(tetracheilostoma_poly_synth_tests tests/tetracheilostoma/libretro/poly_synth_tests.c)
            target_link_libraries(tetracheilostoma_poly_synth_tests PRIVATE tetracheilostoma_frontend)
            add_test(NAME tetracheilostoma_poly_synth COMMAND tetracheilostoma_poly_synth_tests)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                add_executable(tetracheilostoma_libretro_alloc_tests tests/tetracheilostoma/libretro/core_tests.c src/tetracheilostoma/libretro/core.c
                               src/shared/libretro/options.c)
                target_sources(tetracheilostoma_libretro_alloc_tests PRIVATE $<TARGET_OBJECTS:tetracheilostoma_worker_image>)
                target_link_libraries(tetracheilostoma_libretro_alloc_tests PRIVATE tetracheilostoma_frontend)
                target_compile_definitions(tetracheilostoma_libretro_alloc_tests PRIVATE THUMBULATOR_TEST_WRAP_MALLOC=1
                                           THUMBULATOR_EMBEDDED_WORKER=1
                                           TETRACHEILOSTOMA_VERSION="${TETRACHEILOSTOMA_VERSION_FULL}"
                                           TETRACHEILOSTOMA_TEST_VERSION="${TETRACHEILOSTOMA_VERSION_FULL}")
                target_link_options(tetracheilostoma_libretro_alloc_tests PRIVATE "LINKER:--wrap=malloc")
                add_test(NAME tetracheilostoma_libretro_alloc_failure COMMAND tetracheilostoma_libretro_alloc_tests
                         $<TARGET_FILE:tetracheilostoma_worker>)
                set_tests_properties(tetracheilostoma_libretro_alloc_failure PROPERTIES TIMEOUT 10)
            endif()
            add_executable(tetracheilostoma_libretro_abi_tests tests/tetracheilostoma/libretro/abi_tests.c)
            target_include_directories(tetracheilostoma_libretro_abi_tests PRIVATE src/shared/libretro)
            target_compile_definitions(tetracheilostoma_libretro_abi_tests PRIVATE
                                       TETRACHEILOSTOMA_TEST_VERSION="${TETRACHEILOSTOMA_VERSION_FULL}")
            target_link_libraries(tetracheilostoma_libretro_abi_tests PRIVATE ${CMAKE_DL_LIBS})
            add_test(NAME tetracheilostoma_libretro_abi COMMAND tetracheilostoma_libretro_abi_tests $<TARGET_FILE:tetracheilostoma_libretro>)
            add_test(NAME tetracheilostoma_libretro_info
                     COMMAND "${CMAKE_COMMAND}" "-DINFO=${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_libretro.info"
                             "-DPLATFORM=${CMAKE_SYSTEM_NAME}" "-DSOURCE=${PROJECT_SOURCE_DIR}/tetracheilostoma_libretro.info.in"
                             "-DFIRMWARE_INFO=${PROJECT_SOURCE_DIR}/thumbulator_libretro.info.in"
                             "-DTETRACHEILOSTOMA_VERSION=${TETRACHEILOSTOMA_VERSION_FULL}"
                             "-DMODULE=${PROJECT_SOURCE_DIR}/cmake/ConfigureCoreInfo.cmake"
                             "-DTEST_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/nonlinux_test_libretro.info"
                             -P "${PROJECT_SOURCE_DIR}/tests/shared/libretro/info_tests.cmake")
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_executable(tetracheilostoma_embedded_worker_tests tests/tetracheilostoma/libretro/embedded_worker_tests.c)
                add_dependencies(tetracheilostoma_embedded_worker_tests tetracheilostoma_libretro tetracheilostoma_worker)
                add_test(NAME tetracheilostoma_embedded_worker COMMAND tetracheilostoma_embedded_worker_tests
                         $<TARGET_FILE:tetracheilostoma_libretro> $<TARGET_FILE:tetracheilostoma_worker>)
            endif()
        endif()
        add_test(NAME tetracheilostoma_runtime_smoke COMMAND "${TETRACHEILOSTOMA_MP_EXE}" -c
                 "print('Tetracheilostoma MicroPython')")
        set_tests_properties(tetracheilostoma_runtime_smoke PROPERTIES
                             PASS_REGULAR_EXPRESSION "Tetracheilostoma MicroPython")
        add_executable(tetracheilostoma_runtime_tests tests/tetracheilostoma/runtime/runtime_tests.c)
        target_link_libraries(tetracheilostoma_runtime_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_runtime COMMAND tetracheilostoma_runtime_tests)
        add_executable(tetracheilostoma_viper_word_tests tests/tetracheilostoma/runtime/viper_word_tests.c src/tetracheilostoma/runtime/viper_word.c)
        target_include_directories(tetracheilostoma_viper_word_tests PRIVATE src/tetracheilostoma/runtime)
        add_test(NAME tetracheilostoma_viper_word COMMAND tetracheilostoma_viper_word_tests)
        add_executable(tetracheilostoma_poly_gpio_tests tests/tetracheilostoma/runtime/poly_gpio_tests.c src/tetracheilostoma/runtime/poly_gpio.c)
        target_include_directories(tetracheilostoma_poly_gpio_tests PRIVATE src/tetracheilostoma/runtime)
        add_test(NAME tetracheilostoma_poly_gpio COMMAND tetracheilostoma_poly_gpio_tests)
        add_executable(tetracheilostoma_polysynth_compat_tests tests/tetracheilostoma/runtime/polysynth_compat_tests.c)
        target_link_libraries(tetracheilostoma_polysynth_compat_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_polysynth_compat COMMAND tetracheilostoma_polysynth_compat_tests)
        add_executable(tetracheilostoma_ssd1306_tests tests/tetracheilostoma/runtime/ssd1306_tests.c)
        target_link_libraries(tetracheilostoma_ssd1306_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_ssd1306 COMMAND tetracheilostoma_ssd1306_tests)
        add_executable(tetracheilostoma_dualplane_compat_tests tests/tetracheilostoma/runtime/dualplane_compat_tests.c)
        target_link_libraries(tetracheilostoma_dualplane_compat_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_dualplane_compat COMMAND tetracheilostoma_dualplane_compat_tests)
        add_executable(tetracheilostoma_dualplane_worker_tests tests/tetracheilostoma/runtime/dualplane_worker_tests.c)
        target_link_libraries(tetracheilostoma_dualplane_worker_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_dualplane_unknown_driver COMMAND tetracheilostoma_dualplane_worker_tests
                 $<TARGET_FILE:tetracheilostoma_worker>)
        set(THUMBULATOR_UMBY_SOURCE "" CACHE FILEPATH "Optional local Umby&Glow source for compatibility testing")
        if(THUMBULATOR_UMBY_SOURCE)
            get_filename_component(TETRACHEILOSTOMA_UMBY_DIR "${THUMBULATOR_UMBY_SOURCE}" DIRECTORY)
            if(EXISTS "${TETRACHEILOSTOMA_UMBY_DIR}/display.py")
                add_executable(tetracheilostoma_dualplane_identity_tests tests/tetracheilostoma/runtime/dualplane_identity_tests.c)
                target_link_libraries(tetracheilostoma_dualplane_identity_tests PRIVATE tetracheilostoma_frontend)
                add_test(NAME tetracheilostoma_dualplane_identity COMMAND tetracheilostoma_dualplane_identity_tests
                         "${TETRACHEILOSTOMA_UMBY_DIR}/display.py")
                add_test(NAME tetracheilostoma_dualplane_known_driver COMMAND tetracheilostoma_dualplane_worker_tests
                         $<TARGET_FILE:tetracheilostoma_worker> "${TETRACHEILOSTOMA_UMBY_DIR}/display.py")
            endif()
        endif()
        add_executable(tetracheilostoma_ssd1306grey_compat_tests tests/tetracheilostoma/runtime/ssd1306grey_compat_tests.c)
        target_link_libraries(tetracheilostoma_ssd1306grey_compat_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_ssd1306grey_compat COMMAND tetracheilostoma_ssd1306grey_compat_tests)
        set(THUMBULATOR_JOURNEY3DG_SOURCE "" CACHE FILEPATH "Optional local Journey3Dg source for compatibility testing")
        add_executable(tetracheilostoma_ssd1306grey_worker_tests tests/tetracheilostoma/runtime/ssd1306grey_worker_tests.c)
        target_link_libraries(tetracheilostoma_ssd1306grey_worker_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_ssd1306grey_unknown_driver COMMAND tetracheilostoma_ssd1306grey_worker_tests
                 $<TARGET_FILE:tetracheilostoma_worker>)
        if(THUMBULATOR_JOURNEY3DG_SOURCE)
            get_filename_component(TETRACHEILOSTOMA_JOURNEY3DG_DIR "${THUMBULATOR_JOURNEY3DG_SOURCE}" DIRECTORY)
            if(EXISTS "${TETRACHEILOSTOMA_JOURNEY3DG_DIR}/ssd1306grey.py")
                add_test(NAME tetracheilostoma_ssd1306grey_known_driver COMMAND tetracheilostoma_ssd1306grey_worker_tests
                         $<TARGET_FILE:tetracheilostoma_worker> "${TETRACHEILOSTOMA_JOURNEY3DG_DIR}/ssd1306grey.py")
                add_executable(tetracheilostoma_ssd1306grey_identity_tests tests/tetracheilostoma/runtime/ssd1306grey_identity_tests.c)
                target_link_libraries(tetracheilostoma_ssd1306grey_identity_tests PRIVATE tetracheilostoma_frontend)
                add_test(NAME tetracheilostoma_ssd1306grey_identity COMMAND tetracheilostoma_ssd1306grey_identity_tests
                         "${TETRACHEILOSTOMA_JOURNEY3DG_DIR}/ssd1306grey.py")
            endif()
        endif()
        add_executable(tetracheilostoma_font_files_tests tests/tetracheilostoma/runtime/font_files_tests.c)
        target_link_libraries(tetracheilostoma_font_files_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_font_files COMMAND tetracheilostoma_font_files_tests)
        add_executable(tetracheilostoma_saves_tests tests/tetracheilostoma/runtime/saves_tests.c)
        target_link_libraries(tetracheilostoma_saves_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_saves COMMAND tetracheilostoma_saves_tests)
        add_executable(tetracheilostoma_native_import_tests tests/tetracheilostoma/runtime/native_import_tests.c)
        target_link_libraries(tetracheilostoma_native_import_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_native_imports COMMAND tetracheilostoma_native_import_tests)
        add_executable(tetracheilostoma_session_tests tests/tetracheilostoma/runtime/session_tests.c)
        target_link_libraries(tetracheilostoma_session_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_session COMMAND tetracheilostoma_session_tests)
        set_tests_properties(tetracheilostoma_session PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_process_protocol_tests tests/tetracheilostoma/runtime/process_protocol_tests.c)
        target_link_libraries(tetracheilostoma_process_protocol_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_process_protocol COMMAND tetracheilostoma_process_protocol_tests)
        add_executable(tetracheilostoma_replay_tests tests/tetracheilostoma/runtime/replay_tests.c)
        target_link_libraries(tetracheilostoma_replay_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_replay COMMAND tetracheilostoma_replay_tests)
        add_executable(tetracheilostoma_checkpoint_tests tests/tetracheilostoma/runtime/checkpoint_tests.c)
        target_link_libraries(tetracheilostoma_checkpoint_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_checkpoint COMMAND tetracheilostoma_checkpoint_tests)
        add_executable(tetracheilostoma_process_fixture tests/tetracheilostoma/runtime/process_fixture.c)
        add_executable(tetracheilostoma_process_child_tests tests/tetracheilostoma/runtime/process_child_tests.c)
        target_link_libraries(tetracheilostoma_process_child_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_process_child COMMAND tetracheilostoma_process_child_tests $<TARGET_FILE:tetracheilostoma_process_fixture>)
        set_tests_properties(tetracheilostoma_process_child PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_process_transport_tests tests/tetracheilostoma/runtime/process_transport_tests.c)
        target_link_libraries(tetracheilostoma_process_transport_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_process_transport COMMAND tetracheilostoma_process_transport_tests)
        add_executable(tetracheilostoma_worker_tests tests/tetracheilostoma/runtime/worker_tests.c)
        target_link_libraries(tetracheilostoma_worker_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_worker COMMAND tetracheilostoma_worker_tests $<TARGET_FILE:tetracheilostoma_worker>)
        set_tests_properties(tetracheilostoma_worker PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_process_session_tests tests/tetracheilostoma/runtime/process_session_tests.c)
        target_link_libraries(tetracheilostoma_process_session_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_process_session COMMAND tetracheilostoma_process_session_tests $<TARGET_FILE:tetracheilostoma_worker>)
        set_tests_properties(tetracheilostoma_process_session PROPERTIES TIMEOUT 10)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_executable(tetracheilostoma_worker_clock_tests
                tests/tetracheilostoma/runtime/worker_clock_tests.c
                src/tetracheilostoma/runtime/worker_clock.c
                src/tetracheilostoma/runtime/guest_registers.c)
            target_include_directories(tetracheilostoma_worker_clock_tests PRIVATE src/tetracheilostoma/runtime)
            target_link_libraries(tetracheilostoma_worker_clock_tests PRIVATE Threads::Threads)
            target_link_options(tetracheilostoma_worker_clock_tests PRIVATE "LINKER:--wrap=pthread_cond_wait" "LINKER:--wrap=clock_gettime")
            add_test(NAME tetracheilostoma_worker_clock COMMAND tetracheilostoma_worker_clock_tests)
            set_tests_properties(tetracheilostoma_worker_clock PROPERTIES TIMEOUT 5)
            if(TETRACHEILOSTOMA_STATIC_WORKER AND CMAKE_READELF)
                add_test(NAME tetracheilostoma_static_worker_dependencies
                         COMMAND "${CMAKE_COMMAND}" "-DREADELF=${CMAKE_READELF}"
                                 "-DWORKER=$<TARGET_FILE:tetracheilostoma_worker>"
                                 -P "${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/runtime/static_worker_tests.cmake")
            endif()
            add_test(NAME tetracheilostoma_process_session_image
                     COMMAND tetracheilostoma_process_session_tests $<TARGET_FILE:tetracheilostoma_worker> image)
            set_tests_properties(tetracheilostoma_process_session_image PROPERTIES TIMEOUT 10)
            foreach(stream IN ITEMS stdin stdout stderr stdio)
                add_test(NAME tetracheilostoma_process_session_image_${stream}
                         COMMAND tetracheilostoma_process_session_tests $<TARGET_FILE:tetracheilostoma_worker> image-${stream})
                set_tests_properties(tetracheilostoma_process_session_image_${stream} PROPERTIES TIMEOUT 10)
            endforeach()
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                add_executable(tetracheilostoma_worker_image_tests tests/tetracheilostoma/runtime/worker_image_tests.c src/tetracheilostoma/runtime/worker_image.c)
                target_include_directories(tetracheilostoma_worker_image_tests PRIVATE src/tetracheilostoma/runtime)
                target_link_options(tetracheilostoma_worker_image_tests PRIVATE "LINKER:--wrap=syscall"
                                    "LINKER:--wrap=write" "LINKER:--wrap=fchmod" "LINKER:--wrap=fcntl")
                add_test(NAME tetracheilostoma_worker_image_errors COMMAND tetracheilostoma_worker_image_tests)
            endif()
        endif()
        add_executable(tetracheilostoma_mixer_tests tests/tetracheilostoma/runtime/mixer_tests.c)
        target_link_libraries(tetracheilostoma_mixer_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_mixer COMMAND tetracheilostoma_mixer_tests)
        set_tests_properties(tetracheilostoma_mixer PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_assets_tests tests/tetracheilostoma/libretro/assets_tests.c)
        target_link_libraries(tetracheilostoma_assets_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_assets COMMAND tetracheilostoma_assets_tests)
        add_executable(tetracheilostoma_game_storage_tests tests/tetracheilostoma/runtime/game_storage_tests.c)
        target_link_libraries(tetracheilostoma_game_storage_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_game_storage COMMAND tetracheilostoma_game_storage_tests)
        add_executable(tetracheilostoma_game_files_tests tests/tetracheilostoma/libretro/game_files_tests.c)
        target_link_libraries(tetracheilostoma_game_files_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_game_files COMMAND tetracheilostoma_game_files_tests)
        add_executable(tetracheilostoma_thread_bridge_tests tests/tetracheilostoma/libretro/thread_bridge_tests.c)
        target_link_libraries(tetracheilostoma_thread_bridge_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_thread_bridge COMMAND tetracheilostoma_thread_bridge_tests)
        set_tests_properties(tetracheilostoma_thread_bridge PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_process_bridge_tests tests/tetracheilostoma/libretro/process_bridge_tests.c)
        target_link_libraries(tetracheilostoma_process_bridge_tests PRIVATE tetracheilostoma_frontend)
        add_test(NAME tetracheilostoma_process_bridge COMMAND tetracheilostoma_process_bridge_tests $<TARGET_FILE:tetracheilostoma_worker>)
        set_tests_properties(tetracheilostoma_process_bridge PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_libretro_audio_tests tests/tetracheilostoma/libretro/audio_tests.c)
        target_link_libraries(tetracheilostoma_libretro_audio_tests PRIVATE tetracheilostoma_runtime)
        add_test(NAME tetracheilostoma_libretro_audio COMMAND tetracheilostoma_libretro_audio_tests)
        set_tests_properties(tetracheilostoma_libretro_audio PROPERTIES TIMEOUT 10)
        add_executable(tetracheilostoma_1nvader_sprite_tests tests/tetracheilostoma/runtime/1nvader_sprites_tests.c)
        target_link_libraries(tetracheilostoma_1nvader_sprite_tests PRIVATE tetracheilostoma_runtime)
        set(THUMBULATOR_1NVADER_SOURCE "" CACHE FILEPATH "Optional local 1nvader game source for compatibility testing")
        if(THUMBULATOR_1NVADER_SOURCE)
            add_test(NAME tetracheilostoma_1nvader_sprites COMMAND tetracheilostoma_1nvader_sprite_tests "${THUMBULATOR_1NVADER_SOURCE}")
        endif()
        add_executable(tetracheilostoma_1nvader_tests tests/tetracheilostoma/runtime/1nvader_tests.c)
        target_link_libraries(tetracheilostoma_1nvader_tests PRIVATE tetracheilostoma_runtime)
        set(THUMBULATOR_FONT_FILE "" CACHE FILEPATH "Optional local 5x7 font for game compatibility testing")
        add_executable(tetracheilostoma_journey3dg_gate_tests tests/tetracheilostoma/runtime/journey3dg_gate_tests.c)
        target_link_libraries(tetracheilostoma_journey3dg_gate_tests PRIVATE tetracheilostoma_runtime)
        if(THUMBULATOR_JOURNEY3DG_SOURCE AND THUMBULATOR_FONT_FILE)
            add_test(NAME tetracheilostoma_journey3dg_gate COMMAND tetracheilostoma_journey3dg_gate_tests
                     "${THUMBULATOR_JOURNEY3DG_SOURCE}" "${THUMBULATOR_FONT_FILE}")
        endif()
        if(THUMBULATOR_JOURNEY3DG_SOURCE AND TETRACHEILOSTOMA_BUILD_LIBRETRO)
            add_executable(tetracheilostoma_journey3dg_tests tests/tetracheilostoma/libretro/journey3dg_tests.c)
            target_link_libraries(tetracheilostoma_journey3dg_tests PRIVATE tetracheilostoma_libretro)
            target_include_directories(tetracheilostoma_journey3dg_tests PRIVATE src/shared/libretro)
            add_test(NAME tetracheilostoma_journey3dg COMMAND tetracheilostoma_journey3dg_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles"
                     "${THUMBULATOR_JOURNEY3DG_SOURCE}")
            set_tests_properties(tetracheilostoma_journey3dg PROPERTIES TIMEOUT 30)
        endif()
        set(THUMBULATOR_ROCKETCUP_SOURCE "" CACHE FILEPATH "Optional local RocketCup source for compatibility testing")
        set(THUMBULATOR_THEXECUTOR_SOURCE "" CACHE FILEPATH "Optional local Thexecutor source for compatibility testing")
        set(THUMBULATOR_PSDEMO_SOURCE "" CACHE FILEPATH "Optional local PSdemo source for compatibility testing")
        set(THUMBULATOR_TINYMINE_SOURCE "" CACHE FILEPATH "Optional local Tinymine source for compatibility testing")
        if(TETRACHEILOSTOMA_BUILD_LIBRETRO AND (THUMBULATOR_ROCKETCUP_SOURCE OR THUMBULATOR_THEXECUTOR_SOURCE OR THUMBULATOR_PSDEMO_SOURCE OR THUMBULATOR_TINYMINE_SOURCE OR THUMBULATOR_UMBY_SOURCE))
            add_executable(tetracheilostoma_compat_games_tests tests/tetracheilostoma/libretro/compat_games_tests.c)
            target_link_libraries(tetracheilostoma_compat_games_tests PRIVATE tetracheilostoma_libretro tetracheilostoma_frontend)
            target_include_directories(tetracheilostoma_compat_games_tests PRIVATE src/shared/libretro)
            if(THUMBULATOR_TINYMINE_SOURCE)
                add_test(NAME tetracheilostoma_tinymine COMMAND tetracheilostoma_compat_games_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_TINYMINE_SOURCE}" tinymine)
                set_tests_properties(tetracheilostoma_tinymine PROPERTIES TIMEOUT 30)
            endif()
            if(THUMBULATOR_UMBY_SOURCE)
                add_test(NAME tetracheilostoma_umby_startup COMMAND tetracheilostoma_compat_games_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_UMBY_SOURCE}" umby)
                set_tests_properties(tetracheilostoma_umby_startup PROPERTIES TIMEOUT 15)
            endif()
            if(THUMBULATOR_ROCKETCUP_SOURCE)
                add_test(NAME tetracheilostoma_rocketcup COMMAND tetracheilostoma_compat_games_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_ROCKETCUP_SOURCE}" startup)
                set_tests_properties(tetracheilostoma_rocketcup PROPERTIES TIMEOUT 15)
            endif()
            if(THUMBULATOR_PSDEMO_SOURCE)
                add_test(NAME tetracheilostoma_psdemo COMMAND tetracheilostoma_compat_games_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_PSDEMO_SOURCE}" psdemo)
                set_tests_properties(tetracheilostoma_psdemo PROPERTIES TIMEOUT 25)
            endif()
            if(THUMBULATOR_THEXECUTOR_SOURCE)
                add_test(NAME tetracheilostoma_thexecutor COMMAND tetracheilostoma_compat_games_tests
                         "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_THEXECUTOR_SOURCE}" audio)
                set_tests_properties(tetracheilostoma_thexecutor PROPERTIES TIMEOUT 20)
            endif()
        endif()
        set(THUMBULATOR_TINYGOLF_SOURCE "" CACHE FILEPATH "Optional local TinyGolf source for compatibility testing")
        if(THUMBULATOR_TINYGOLF_SOURCE AND TETRACHEILOSTOMA_BUILD_LIBRETRO)
            add_executable(tetracheilostoma_tinygolf_tests tests/tetracheilostoma/libretro/tinygolf_tests.c)
            target_link_libraries(tetracheilostoma_tinygolf_tests PRIVATE tetracheilostoma_libretro tetracheilostoma_frontend)
            target_include_directories(tetracheilostoma_tinygolf_tests PRIVATE src/shared/libretro)
            add_test(NAME tetracheilostoma_tinygolf COMMAND tetracheilostoma_tinygolf_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_TINYGOLF_SOURCE}" masked)
            set_tests_properties(tetracheilostoma_tinygolf PROPERTIES TIMEOUT 30)
            add_test(NAME tetracheilostoma_tinygolf_exposed COMMAND tetracheilostoma_tinygolf_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_TINYGOLF_SOURCE}" exposed)
            set_tests_properties(tetracheilostoma_tinygolf_exposed PROPERTIES TIMEOUT 30)
            add_test(NAME tetracheilostoma_tinygolf_settings COMMAND tetracheilostoma_tinygolf_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_TINYGOLF_SOURCE}" settings)
            set_tests_properties(tetracheilostoma_tinygolf_settings PROPERTIES TIMEOUT 35)
        endif()
        set(THUMBULATOR_TINYFREDDY_SOURCE "" CACHE FILEPATH "Optional local TinyFreddy source for compatibility testing")
        if(THUMBULATOR_TINYFREDDY_SOURCE AND TETRACHEILOSTOMA_BUILD_LIBRETRO)
            add_executable(tetracheilostoma_tinyfreddy_tests tests/tetracheilostoma/libretro/tinyfreddy_tests.c)
            target_link_libraries(tetracheilostoma_tinyfreddy_tests PRIVATE tetracheilostoma_libretro tetracheilostoma_frontend)
            target_include_directories(tetracheilostoma_tinyfreddy_tests PRIVATE src/shared/libretro)
            add_test(NAME tetracheilostoma_tinyfreddy COMMAND tetracheilostoma_tinyfreddy_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor" "${THUMBULATOR_TINYFREDDY_SOURCE}")
            set_tests_properties(tetracheilostoma_tinyfreddy PROPERTIES TIMEOUT 20)
            get_filename_component(TETRACHEILOSTOMA_TINYFREDDY_DIR "${THUMBULATOR_TINYFREDDY_SOURCE}" DIRECTORY)
            get_filename_component(TETRACHEILOSTOMA_GAMES_ROOT "${TETRACHEILOSTOMA_TINYFREDDY_DIR}" DIRECTORY)
            set(TETRACHEILOSTOMA_POLYSYNTH_FIXTURES "${TETRACHEILOSTOMA_TINYFREDDY_DIR}/polysynth.py")
            foreach(GAME IN ITEMS MidiPlayer PSdemo)
                if(EXISTS "${TETRACHEILOSTOMA_GAMES_ROOT}/${GAME}/polysynth.py")
                    list(APPEND TETRACHEILOSTOMA_POLYSYNTH_FIXTURES "${TETRACHEILOSTOMA_GAMES_ROOT}/${GAME}/polysynth.py")
                endif()
            endforeach()
            add_executable(tetracheilostoma_polysynth_identity_tests tests/tetracheilostoma/runtime/polysynth_identity_tests.c)
            target_link_libraries(tetracheilostoma_polysynth_identity_tests PRIVATE tetracheilostoma_frontend)
            add_test(NAME tetracheilostoma_polysynth_identity COMMAND tetracheilostoma_polysynth_identity_tests
                     ${TETRACHEILOSTOMA_POLYSYNTH_FIXTURES})
        endif()
        if(THUMBULATOR_1NVADER_SOURCE AND THUMBULATOR_FONT_FILE)
            add_test(NAME tetracheilostoma_1nvader_game COMMAND tetracheilostoma_1nvader_tests
                     "${THUMBULATOR_1NVADER_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(tetracheilostoma_1nvader_game PROPERTIES TIMEOUT 10)
            if(TETRACHEILOSTOMA_BUILD_LIBRETRO)
                add_test(NAME tetracheilostoma_libretro_1nvader_game COMMAND tetracheilostoma_libretro_tests
                         $<TARGET_FILE:tetracheilostoma_worker>
                         "${THUMBULATOR_1NVADER_SOURCE}" "${THUMBULATOR_FONT_FILE}" 1nvader)
                set_tests_properties(tetracheilostoma_libretro_1nvader_game PROPERTIES TIMEOUT 10)
            endif()
        endif()
        add_executable(tetracheilostoma_magic8ball_tests tests/tetracheilostoma/runtime/magic8ball_tests.c)
        target_link_libraries(tetracheilostoma_magic8ball_tests PRIVATE tetracheilostoma_runtime)
        set(THUMBULATOR_MAGIC8BALL_SOURCE "" CACHE FILEPATH "Optional local Magic8Ball source for compatibility testing")
        if(THUMBULATOR_MAGIC8BALL_SOURCE)
            if(THUMBULATOR_FONT_FILE)
                add_test(NAME tetracheilostoma_magic8ball_game COMMAND tetracheilostoma_magic8ball_tests
                         "${THUMBULATOR_MAGIC8BALL_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            else()
                add_test(NAME tetracheilostoma_magic8ball_game COMMAND tetracheilostoma_magic8ball_tests "${THUMBULATOR_MAGIC8BALL_SOURCE}")
            endif()
            add_executable(tetracheilostoma_tinycalc_tests tests/tetracheilostoma/runtime/tinycalc_tests.c)
            target_link_libraries(tetracheilostoma_tinycalc_tests PRIVATE tetracheilostoma_runtime)
            set(THUMBULATOR_TINYCALC_SOURCE "" CACHE FILEPATH "Optional local TinyCalc source for compatibility testing")
            set(THUMBULATOR_FONT8_FILE "" CACHE FILEPATH "Optional local 8x8 font for game compatibility testing")
            if(THUMBULATOR_TINYCALC_SOURCE AND THUMBULATOR_FONT_FILE AND THUMBULATOR_FONT8_FILE)
                add_test(NAME tetracheilostoma_tinycalc_game COMMAND tetracheilostoma_tinycalc_tests
                         "${THUMBULATOR_TINYCALC_SOURCE}" "${THUMBULATOR_FONT_FILE}" "${THUMBULATOR_FONT8_FILE}")
                set_tests_properties(tetracheilostoma_tinycalc_game PROPERTIES TIMEOUT 10)
            endif()
            set_tests_properties(tetracheilostoma_magic8ball_game PROPERTIES TIMEOUT 10)
        endif()
        add_executable(tetracheilostoma_coin_tests tests/tetracheilostoma/runtime/coinflip_assets_tests.c)
        target_link_libraries(tetracheilostoma_coin_tests PRIVATE tetracheilostoma_runtime)
        set(THUMBULATOR_COIN_FILE "" CACHE FILEPATH "Optional local Coinflip sprite asset for compatibility testing")
        if(THUMBULATOR_COIN_FILE)
            add_test(NAME tetracheilostoma_coin_sprites COMMAND tetracheilostoma_coin_tests)
            set_tests_properties(tetracheilostoma_coin_sprites PROPERTIES ENVIRONMENT "THUMBULATOR_COIN_FILE=${THUMBULATOR_COIN_FILE}")
        endif()
        add_executable(tetracheilostoma_fifteen_tests tests/tetracheilostoma/runtime/fifteen_tests.c)
        target_link_libraries(tetracheilostoma_fifteen_tests PRIVATE tetracheilostoma_runtime)
        set(THUMBULATOR_FIFTEEN_SOURCE "" CACHE FILEPATH "Optional local Fifteen game source for compatibility testing")
        if(THUMBULATOR_FIFTEEN_SOURCE AND THUMBULATOR_FONT_FILE)
            if(TETRACHEILOSTOMA_BUILD_LIBRETRO)
                add_test(NAME tetracheilostoma_libretro_fifteen_game COMMAND tetracheilostoma_libretro_tests
                         $<TARGET_FILE:tetracheilostoma_worker>
                         "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
                set_tests_properties(tetracheilostoma_libretro_fifteen_game PROPERTIES TIMEOUT 10)
            endif()
            add_test(NAME tetracheilostoma_fifteen_game COMMAND tetracheilostoma_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(tetracheilostoma_fifteen_game PROPERTIES TIMEOUT 10)
            add_executable(tetracheilostoma_libretro_fifteen_tests tests/tetracheilostoma/libretro/fifteen_tests.c)
            target_link_libraries(tetracheilostoma_libretro_fifteen_tests PRIVATE tetracheilostoma_runtime)
            add_test(NAME tetracheilostoma_libretro_fifteen COMMAND tetracheilostoma_libretro_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(tetracheilostoma_libretro_fifteen PROPERTIES TIMEOUT 10)
            add_executable(tetracheilostoma_process_libretro_fifteen_tests tests/tetracheilostoma/libretro/process_fifteen_tests.c)
            target_link_libraries(tetracheilostoma_process_libretro_fifteen_tests PRIVATE tetracheilostoma_frontend)
            add_test(NAME tetracheilostoma_process_libretro_fifteen COMMAND tetracheilostoma_process_libretro_fifteen_tests
                     $<TARGET_FILE:tetracheilostoma_worker>
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(tetracheilostoma_process_libretro_fifteen PROPERTIES TIMEOUT 10)
        endif()
    endif()
endif()
