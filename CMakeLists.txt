cmake_minimum_required(VERSION 3.16)
project(thumbulator LANGUAGES C)

add_library(thumby_shared STATIC src/shared/thumby/framebuffer.c src/shared/thumby/tone.c)
target_include_directories(thumby_shared PUBLIC src/shared/thumby)
target_compile_features(thumby_shared PUBLIC c_std_11)
set_target_properties(thumby_shared PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

option(THUMBULATOR_BUILD_HARDWARE "Build the Thumbulator hardware-emulation model" ON)
if(THUMBULATOR_BUILD_HARDWARE)
    add_library(thumbulator_core STATIC src/thumbulator/rp2040/rp2040.c src/thumbulator/rp2040/cpu.c src/thumbulator/rp2040/exception.c src/thumbulator/rp2040/ssi.c src/thumbulator/rp2040/flash.c src/thumbulator/rp2040/divider.c src/thumbulator/rp2040/pio.c src/thumbulator/rp2040/gpio.c src/thumbulator/rp2040/spi.c src/thumbulator/rp2040/timer.c src/thumbulator/rp2040/dma.c src/thumbulator/rp2040/pwm.c src/thumbulator/board/firmware.c src/thumbulator/board/display.c src/thumbulator/board/machine.c src/thumbulator/board/buttons.c src/thumbulator/devices/ssd1306.c)
    target_include_directories(thumbulator_core PUBLIC src/thumbulator/rp2040 src/thumbulator/board src/thumbulator/devices)
    target_compile_features(thumbulator_core PUBLIC c_std_11)
    target_link_libraries(thumbulator_core PUBLIC thumby_shared)
    set_target_properties(thumbulator_core PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
endif()

option(THUMBULATOR_NATIVE_DEV "Build the experimental host MicroPython development runtime" OFF)
option(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL "Build the experimental Tetracheilostoma libretro core" OFF)
if(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL AND NOT THUMBULATOR_NATIVE_DEV)
    message(FATAL_ERROR "The experimental core requires THUMBULATOR_NATIVE_DEV")
endif()
if(THUMBULATOR_NATIVE_DEV)
    if(NOT UNIX OR CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "The experimental MicroPython development runtime requires a native Unix build")
    endif()
    find_program(THUMBULATOR_MAKE NAMES gmake make)
    if(NOT THUMBULATOR_MAKE)
        message(FATAL_ERROR "GNU Make is required for the MicroPython development runtime")
    endif()
    find_package(Threads REQUIRED)
    option(THUMBULATOR_NATIVE_STATIC_WORKER "Statically link the Linux native worker" OFF)
    if(THUMBULATOR_NATIVE_STATIC_WORKER AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "Static native worker linking is supported only on Linux")
    endif()
    set(THUMBULATOR_SPRITE_SOURCE "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/thumbySprite.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${THUMBULATOR_SPRITE_SOURCE}")
    file(READ "${THUMBULATOR_SPRITE_SOURCE}" THUMBULATOR_SPRITE_CODE)
    string(REPLACE "    @micropython.native\n" "" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\\" "\\\\" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\"" "\\\"" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/native_sprite_source.h.in"
         "static const char thumbulator_sprite_source[] =\n\"${THUMBULATOR_SPRITE_CODE}\";\n")
    configure_file("${CMAKE_CURRENT_BINARY_DIR}/native_sprite_source.h.in"
                   "${CMAKE_CURRENT_BINARY_DIR}/native_sprite_source.h" COPYONLY)
    set(THUMBULATOR_MP_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-native-safe")
    set(THUMBULATOR_MP_EXE "${THUMBULATOR_MP_BUILD}/micropython")
    set(THUMBULATOR_MP_LIB "${THUMBULATOR_MP_BUILD}/libmicropython.a")
    add_custom_target(micropython_native ALL
        COMMAND "${THUMBULATOR_MAKE}" -C "${PROJECT_SOURCE_DIR}/deps/micropython/ports/unix"
                VARIANT=standard "VARIANT_DIR=${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/variant"
                "BUILD=${THUMBULATOR_MP_BUILD}" "PROG=${THUMBULATOR_MP_EXE}"
                "CC=${CMAKE_C_COMPILER}" "AR=${CMAKE_AR}" FROZEN_MANIFEST=
                MICROPY_PY_BTREE=0 MICROPY_PY_FFI=0 MICROPY_PY_USSL=0
                MICROPY_PY_SOCKET=0 MICROPY_PY_THREAD=0 MICROPY_PY_TERMIOS=0
                MICROPY_USE_READLINE=0 "USER_C_MODULES=${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/usermods"
                "CFLAGS_EXTRA=-DMICROPY_NLR_SETJMP=1 -include ${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/usermods/vm_hook/vm_hook.h"
                "CWARN=-Wall -Wextra -Wno-unused-parameter"
                "LIBMICROPYTHON=${THUMBULATOR_MP_LIB}" all "${THUMBULATOR_MP_LIB}"
        BYPRODUCTS "${THUMBULATOR_MP_EXE}" "${THUMBULATOR_MP_LIB}"
        VERBATIM)
    add_library(thumbulator_frontend STATIC src/tetracheilostoma/runtime/process_protocol.c src/tetracheilostoma/runtime/process_child.c
                src/tetracheilostoma/runtime/process_transport.c src/tetracheilostoma/runtime/process_session.c src/shared/libretro/input.c
                src/tetracheilostoma/libretro/audio_bridge.c src/tetracheilostoma/libretro/audio_state.c src/tetracheilostoma/libretro/process_bridge.c src/tetracheilostoma/libretro/assets.c src/tetracheilostoma/libretro/game_files.c src/tetracheilostoma/runtime/worker_files.c)
    target_include_directories(thumbulator_frontend PUBLIC src/tetracheilostoma/runtime
                               src/tetracheilostoma/libretro src/shared/libretro)
    target_compile_features(thumbulator_frontend PUBLIC c_std_11)
    target_link_libraries(thumbulator_frontend PUBLIC thumby_shared)
    set_target_properties(thumbulator_frontend PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(thumbulator_frontend PRIVATE src/tetracheilostoma/runtime/worker_image.c)
    endif()
    add_library(thumbulator_native STATIC src/tetracheilostoma/runtime/runtime.c src/tetracheilostoma/runtime/display.c src/tetracheilostoma/runtime/buttons.c src/tetracheilostoma/runtime/audio.c src/tetracheilostoma/runtime/sprite.c src/tetracheilostoma/runtime/machine_compat.c src/tetracheilostoma/runtime/grayscale_compat.c src/tetracheilostoma/runtime/font_assets.c
                src/tetracheilostoma/runtime/session.c src/tetracheilostoma/runtime/mixer.c src/tetracheilostoma/libretro/thread_bridge.c src/tetracheilostoma/libretro/audio_session.c)
    add_dependencies(thumbulator_native micropython_native)
    target_include_directories(thumbulator_native PUBLIC src/tetracheilostoma/runtime
        src/tetracheilostoma/libretro src/shared/libretro PRIVATE
        deps/micropython deps/micropython/ports/unix
        src/tetracheilostoma/runtime/variant "${THUMBULATOR_MP_BUILD}" "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(thumbulator_native PRIVATE UNIX MICROPY_NLR_SETJMP=1)
    target_compile_features(thumbulator_native PUBLIC c_std_11)
    target_link_libraries(thumbulator_native PUBLIC thumbulator_frontend "${THUMBULATOR_MP_LIB}" Threads::Threads m)
    add_executable(thumbulator_native_worker src/tetracheilostoma/runtime/worker_main.c)
    target_link_libraries(thumbulator_native_worker PRIVATE thumbulator_native)
    if(THUMBULATOR_NATIVE_STATIC_WORKER)
        target_link_options(thumbulator_native_worker PRIVATE -static)
    endif()
    if(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL)
        add_library(tetracheilostoma_libretro SHARED src/tetracheilostoma/libretro/core.c src/shared/libretro/options.c)
        add_custom_target(thumbulator_native_libretro DEPENDS tetracheilostoma_libretro)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            enable_language(ASM)
            set(THUMBULATOR_WORKER_IMAGE "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_worker_image.S")
            add_custom_command(OUTPUT "${THUMBULATOR_WORKER_IMAGE}"
                COMMAND "${CMAKE_COMMAND}" "-DINPUT=$<TARGET_FILE:thumbulator_native_worker>"
                        "-DOUTPUT=${THUMBULATOR_WORKER_IMAGE}"
                        -P "${PROJECT_SOURCE_DIR}/cmake/EmbedWorker.cmake"
                DEPENDS thumbulator_native_worker "${PROJECT_SOURCE_DIR}/cmake/EmbedWorker.cmake"
                VERBATIM)
            add_library(thumbulator_worker_image OBJECT "${THUMBULATOR_WORKER_IMAGE}")
            target_sources(tetracheilostoma_libretro PRIVATE $<TARGET_OBJECTS:thumbulator_worker_image>)
            target_compile_definitions(tetracheilostoma_libretro PRIVATE THUMBULATOR_EMBEDDED_WORKER=1)
        endif()
        target_link_libraries(tetracheilostoma_libretro PRIVATE thumbulator_frontend)
        set_target_properties(tetracheilostoma_libretro PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
        include(cmake/ConfigureCoreInfo.cmake)
        thumbulator_configure_core_info("${PROJECT_SOURCE_DIR}/tetracheilostoma_libretro.info"
                                       "${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_libretro.info"
                                       "${CMAKE_SYSTEM_NAME}")
    endif()
endif()

option(THUMBULATOR_LIBRETRO_EXPERIMENTAL "Build the experimental Thumbulator libretro core" OFF)
if(THUMBULATOR_LIBRETRO_EXPERIMENTAL)
    if(NOT THUMBULATOR_BUILD_HARDWARE)
        message(FATAL_ERROR "The Thumbulator libretro core requires THUMBULATOR_BUILD_HARDWARE")
    endif()
    add_library(thumbulator_libretro SHARED src/thumbulator/libretro/core.c src/thumbulator/libretro/audio.c src/thumbulator/libretro/display_exposure.c src/thumbulator/libretro/image_files.c
                src/thumbulator/libretro/session.c src/thumbulator/libretro/python_game.c
                src/thumbulator/libretro/companions.c src/shared/libretro/input.c src/shared/libretro/options.c
                deps/micropython/lib/littlefs/lfs2.c deps/micropython/lib/littlefs/lfs2_util.c)
    target_compile_definitions(thumbulator_libretro PRIVATE THUMBULATOR_LIBRETRO_HARDWARE=1)
    target_include_directories(thumbulator_libretro PRIVATE src/thumbulator/libretro src/shared/libretro
                               deps/micropython/lib/littlefs)
    target_link_libraries(thumbulator_libretro PRIVATE thumbulator_core)
    set_target_properties(thumbulator_libretro PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden)
    configure_file("${PROJECT_SOURCE_DIR}/thumbulator_libretro.info"
                   "${CMAKE_CURRENT_BINARY_DIR}/thumbulator_libretro.info" COPYONLY)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(tone_tests tests/shared/tone_tests.c)
    target_link_libraries(tone_tests PRIVATE thumby_shared)
    add_test(NAME tone_unit COMMAND tone_tests)
    add_executable(libretro_input_tests tests/shared/libretro/input_tests.c src/shared/libretro/input.c)
    target_include_directories(libretro_input_tests PRIVATE src/shared/libretro)
    target_link_libraries(libretro_input_tests PRIVATE thumby_shared)
    add_test(NAME libretro_input COMMAND libretro_input_tests)
    add_executable(libretro_options_tests tests/shared/libretro/options_tests.c src/shared/libretro/options.c)
    target_include_directories(libretro_options_tests PRIVATE src/shared/libretro)
    add_test(NAME libretro_options COMMAND libretro_options_tests)
    if(THUMBULATOR_BUILD_HARDWARE)
        if(THUMBULATOR_LIBRETRO_EXPERIMENTAL)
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
        add_executable(rp2040_xosc_tests tests/thumbulator/rp2040/xosc_tests.c)
        target_link_libraries(rp2040_xosc_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_xosc COMMAND rp2040_xosc_tests)
        add_executable(rp2040_pll_tests tests/thumbulator/rp2040/pll_tests.c)
        target_link_libraries(rp2040_pll_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_pll COMMAND rp2040_pll_tests)
        add_executable(rp2040_clock_tests tests/thumbulator/rp2040/clock_tests.c)
        target_link_libraries(rp2040_clock_tests PRIVATE thumbulator_core)
        add_test(NAME rp2040_clock COMMAND rp2040_clock_tests)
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
    if(THUMBULATOR_LIBRETRO_EXPERIMENTAL)
        add_executable(firmware_audio_tests tests/thumbulator/libretro/audio_tests.c src/thumbulator/libretro/audio.c)
        target_include_directories(firmware_audio_tests PRIVATE src/thumbulator/libretro)
        target_link_libraries(firmware_audio_tests PRIVATE thumbulator_core)
        add_test(NAME firmware_audio COMMAND firmware_audio_tests)
        add_executable(firmware_libretro_tests tests/thumbulator/libretro/core_tests.c)
        target_include_directories(firmware_libretro_tests PRIVATE src/shared/libretro)
        target_link_libraries(firmware_libretro_tests PRIVATE thumbulator_libretro)
        add_test(NAME firmware_libretro COMMAND firmware_libretro_tests
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/TClogo.bin"
                 "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin")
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
        if(UNIX)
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
        if(THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE)
            add_executable(firmware_grayscale_game_tests tests/thumbulator/libretro/grayscale_game_tests.c)
            target_include_directories(firmware_grayscale_game_tests PRIVATE src/shared/libretro)
            target_link_libraries(firmware_grayscale_game_tests PRIVATE thumbulator_libretro)
            add_test(NAME firmware_thumbdoku_grayscale COMMAND firmware_grayscale_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE}")
            set_tests_properties(firmware_thumbdoku_grayscale PROPERTIES TIMEOUT 300)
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
            add_test(NAME firmware_tinyblocks_game COMMAND firmware_game_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor"
                     "${THUMBULATOR_FIRMWARE_TINYBLOCKS_SOURCE}"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin" tinyblocks)
            set_tests_properties(firmware_tinyblocks_game PROPERTIES TIMEOUT 300)
        endif()
    endif()
    if(THUMBULATOR_NATIVE_DEV)
        option(THUMBULATOR_CHECKPOINT_PROTOTYPE "Build the isolated MicroPython suspension experiment" OFF)
        if(THUMBULATOR_CHECKPOINT_PROTOTYPE)
            set(THUMBULATOR_PROBE_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-checkpoint-probe")
            set(THUMBULATOR_PROBE_LIB "${THUMBULATOR_PROBE_BUILD}/libmicropython.a")
            set(THUMBULATOR_PROBE_HOOK "${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/checkpoint_vm/usermods/probe/probe.h")
            add_custom_target(micropython_checkpoint_probe
                COMMAND "${THUMBULATOR_MAKE}" -C "${PROJECT_SOURCE_DIR}/deps/micropython/ports/unix"
                        VARIANT=standard "VARIANT_DIR=${PROJECT_SOURCE_DIR}/src/tetracheilostoma/runtime/variant"
                        "BUILD=${THUMBULATOR_PROBE_BUILD}" "PROG=${THUMBULATOR_PROBE_BUILD}/micropython"
                        "CC=${CMAKE_C_COMPILER}" "AR=${CMAKE_AR}" FROZEN_MANIFEST=
                        MICROPY_PY_BTREE=0 MICROPY_PY_FFI=0 MICROPY_PY_USSL=0
                        MICROPY_PY_SOCKET=0 MICROPY_PY_THREAD=0 MICROPY_PY_TERMIOS=0
                        MICROPY_USE_READLINE=0 "USER_C_MODULES=${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/checkpoint_vm/usermods"
                        "CFLAGS_EXTRA=-DMICROPY_NLR_SETJMP=1 -DMICROPY_STACKLESS=1 -DMICROPY_STACKLESS_STRICT=1 -include ${THUMBULATOR_PROBE_HOOK}"
                        "CWARN=-Wall -Wextra -Wno-unused-parameter"
                        "LIBMICROPYTHON=${THUMBULATOR_PROBE_LIB}" "${THUMBULATOR_PROBE_LIB}"
                BYPRODUCTS "${THUMBULATOR_PROBE_LIB}"
                VERBATIM)
            add_executable(checkpoint_suspension_tests tests/tetracheilostoma/checkpoint_vm/suspension_tests.c
                           src/tetracheilostoma/runtime/display.c src/tetracheilostoma/runtime/buttons.c src/tetracheilostoma/runtime/usermods/vm_hook/vm_hook.c)
            add_dependencies(checkpoint_suspension_tests micropython_checkpoint_probe)
            target_include_directories(checkpoint_suspension_tests PRIVATE
                tests/tetracheilostoma/checkpoint_vm/usermods/probe src/tetracheilostoma/runtime
                deps/micropython deps/micropython/ports/unix
                src/tetracheilostoma/runtime/variant "${THUMBULATOR_PROBE_BUILD}")
            target_compile_definitions(checkpoint_suspension_tests PRIVATE UNIX MICROPY_NLR_SETJMP=1
                                       MICROPY_STACKLESS=1 MICROPY_STACKLESS_STRICT=1)
            target_compile_features(checkpoint_suspension_tests PRIVATE c_std_11)
            target_link_libraries(checkpoint_suspension_tests PRIVATE thumby_shared
                                  "${THUMBULATOR_PROBE_LIB}" Threads::Threads m)
            add_test(NAME checkpoint_suspension COMMAND checkpoint_suspension_tests)
            set_tests_properties(checkpoint_suspension PROPERTIES TIMEOUT 10)
        endif()
        if(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL)
            add_executable(libretro_core_tests tests/tetracheilostoma/libretro/core_tests.c)
            target_link_libraries(libretro_core_tests PRIVATE tetracheilostoma_libretro)
            target_include_directories(libretro_core_tests PRIVATE src/shared/libretro)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_compile_definitions(libretro_core_tests PRIVATE THUMBULATOR_EMBEDDED_WORKER=1)
            endif()
            add_test(NAME libretro_core COMMAND libretro_core_tests $<TARGET_FILE:thumbulator_native_worker>)
            set_tests_properties(libretro_core PROPERTIES TIMEOUT 10)
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                add_executable(libretro_core_alloc_tests tests/tetracheilostoma/libretro/core_tests.c src/tetracheilostoma/libretro/core.c
                               src/shared/libretro/options.c)
                target_sources(libretro_core_alloc_tests PRIVATE $<TARGET_OBJECTS:thumbulator_worker_image>)
                target_link_libraries(libretro_core_alloc_tests PRIVATE thumbulator_frontend)
                target_compile_definitions(libretro_core_alloc_tests PRIVATE THUMBULATOR_TEST_WRAP_MALLOC=1
                                           THUMBULATOR_EMBEDDED_WORKER=1)
                target_link_options(libretro_core_alloc_tests PRIVATE "LINKER:--wrap=malloc")
                add_test(NAME libretro_core_alloc_failure COMMAND libretro_core_alloc_tests
                         $<TARGET_FILE:thumbulator_native_worker>)
                set_tests_properties(libretro_core_alloc_failure PROPERTIES TIMEOUT 10)
            endif()
            add_executable(libretro_abi_tests tests/tetracheilostoma/libretro/abi_tests.c)
            target_include_directories(libretro_abi_tests PRIVATE src/shared/libretro)
            target_link_libraries(libretro_abi_tests PRIVATE ${CMAKE_DL_LIBS})
            add_test(NAME libretro_abi COMMAND libretro_abi_tests $<TARGET_FILE:tetracheilostoma_libretro>)
            add_test(NAME libretro_info
                     COMMAND "${CMAKE_COMMAND}" "-DINFO=${CMAKE_CURRENT_BINARY_DIR}/tetracheilostoma_libretro.info"
                             "-DPLATFORM=${CMAKE_SYSTEM_NAME}" "-DSOURCE=${PROJECT_SOURCE_DIR}/tetracheilostoma_libretro.info"
                             "-DFIRMWARE_INFO=${PROJECT_SOURCE_DIR}/thumbulator_libretro.info"
                             "-DMODULE=${PROJECT_SOURCE_DIR}/cmake/ConfigureCoreInfo.cmake"
                             "-DTEST_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/nonlinux_test_libretro.info"
                             -P "${PROJECT_SOURCE_DIR}/tests/shared/libretro/info_tests.cmake")
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                add_executable(native_embedded_image_tests tests/tetracheilostoma/libretro/embedded_worker_tests.c)
                add_dependencies(native_embedded_image_tests tetracheilostoma_libretro thumbulator_native_worker)
                add_test(NAME native_embedded_image COMMAND native_embedded_image_tests
                         $<TARGET_FILE:tetracheilostoma_libretro> $<TARGET_FILE:thumbulator_native_worker>)
            endif()
        endif()
        add_test(NAME native_runtime_smoke COMMAND "${THUMBULATOR_MP_EXE}" -c
                 "print('Thumbulator native MicroPython')")
        set_tests_properties(native_runtime_smoke PROPERTIES
                             PASS_REGULAR_EXPRESSION "Thumbulator native MicroPython")
        add_executable(native_tests tests/tetracheilostoma/runtime/runtime_tests.c)
        target_link_libraries(native_tests PRIVATE thumbulator_native)
        add_test(NAME native_embed COMMAND native_tests)
        add_executable(native_session_tests tests/tetracheilostoma/runtime/session_tests.c)
        target_link_libraries(native_session_tests PRIVATE thumbulator_native)
        add_test(NAME native_session COMMAND native_session_tests)
        set_tests_properties(native_session PROPERTIES TIMEOUT 10)
        add_executable(native_process_protocol_tests tests/tetracheilostoma/runtime/process_protocol_tests.c)
        target_link_libraries(native_process_protocol_tests PRIVATE thumbulator_frontend)
        add_test(NAME native_process_protocol COMMAND native_process_protocol_tests)
        add_executable(native_process_fixture tests/tetracheilostoma/runtime/process_fixture.c)
        add_executable(native_process_child_tests tests/tetracheilostoma/runtime/process_child_tests.c)
        target_link_libraries(native_process_child_tests PRIVATE thumbulator_frontend)
        add_test(NAME native_process_child COMMAND native_process_child_tests $<TARGET_FILE:native_process_fixture>)
        set_tests_properties(native_process_child PROPERTIES TIMEOUT 10)
        add_executable(native_process_transport_tests tests/tetracheilostoma/runtime/process_transport_tests.c)
        target_link_libraries(native_process_transport_tests PRIVATE thumbulator_frontend)
        add_test(NAME native_process_transport COMMAND native_process_transport_tests)
        add_executable(native_worker_tests tests/tetracheilostoma/runtime/worker_tests.c)
        target_link_libraries(native_worker_tests PRIVATE thumbulator_frontend)
        add_test(NAME native_worker COMMAND native_worker_tests $<TARGET_FILE:thumbulator_native_worker>)
        set_tests_properties(native_worker PROPERTIES TIMEOUT 10)
        add_executable(native_process_session_tests tests/tetracheilostoma/runtime/process_session_tests.c)
        target_link_libraries(native_process_session_tests PRIVATE thumbulator_frontend)
        add_test(NAME native_process_session COMMAND native_process_session_tests $<TARGET_FILE:thumbulator_native_worker>)
        set_tests_properties(native_process_session PROPERTIES TIMEOUT 10)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            if(THUMBULATOR_NATIVE_STATIC_WORKER AND CMAKE_READELF)
                add_test(NAME native_static_worker_dependencies
                         COMMAND "${CMAKE_COMMAND}" "-DREADELF=${CMAKE_READELF}"
                                 "-DWORKER=$<TARGET_FILE:thumbulator_native_worker>"
                                 -P "${PROJECT_SOURCE_DIR}/tests/tetracheilostoma/runtime/static_worker_tests.cmake")
            endif()
            add_test(NAME native_process_session_image
                     COMMAND native_process_session_tests $<TARGET_FILE:thumbulator_native_worker> image)
            set_tests_properties(native_process_session_image PROPERTIES TIMEOUT 10)
            foreach(stream IN ITEMS stdin stdout stderr stdio)
                add_test(NAME native_process_session_image_${stream}
                         COMMAND native_process_session_tests $<TARGET_FILE:thumbulator_native_worker> image-${stream})
                set_tests_properties(native_process_session_image_${stream} PROPERTIES TIMEOUT 10)
            endforeach()
            if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
                add_executable(native_worker_image_tests tests/tetracheilostoma/runtime/worker_image_tests.c src/tetracheilostoma/runtime/worker_image.c)
                target_include_directories(native_worker_image_tests PRIVATE src/tetracheilostoma/runtime)
                target_link_options(native_worker_image_tests PRIVATE "LINKER:--wrap=memfd_create"
                                    "LINKER:--wrap=write" "LINKER:--wrap=fchmod" "LINKER:--wrap=fcntl")
                add_test(NAME native_worker_image_errors COMMAND native_worker_image_tests)
            endif()
        endif()
        add_executable(native_mixer_tests tests/tetracheilostoma/runtime/mixer_tests.c)
        target_link_libraries(native_mixer_tests PRIVATE thumbulator_native)
        add_test(NAME native_mixer COMMAND native_mixer_tests)
        set_tests_properties(native_mixer PROPERTIES TIMEOUT 10)
        add_executable(libretro_assets_tests tests/tetracheilostoma/libretro/assets_tests.c)
        target_link_libraries(libretro_assets_tests PRIVATE thumbulator_frontend)
        add_test(NAME libretro_assets COMMAND libretro_assets_tests)
        add_executable(libretro_game_files_tests tests/tetracheilostoma/libretro/game_files_tests.c)
        target_link_libraries(libretro_game_files_tests PRIVATE thumbulator_frontend)
        add_test(NAME libretro_game_files COMMAND libretro_game_files_tests)
        add_executable(libretro_bridge_tests tests/tetracheilostoma/libretro/thread_bridge_tests.c)
        target_link_libraries(libretro_bridge_tests PRIVATE thumbulator_native)
        add_test(NAME libretro_bridge COMMAND libretro_bridge_tests)
        set_tests_properties(libretro_bridge PROPERTIES TIMEOUT 10)
        add_executable(libretro_process_bridge_tests tests/tetracheilostoma/libretro/process_bridge_tests.c)
        target_link_libraries(libretro_process_bridge_tests PRIVATE thumbulator_frontend)
        add_test(NAME libretro_process_bridge COMMAND libretro_process_bridge_tests $<TARGET_FILE:thumbulator_native_worker>)
        set_tests_properties(libretro_process_bridge PROPERTIES TIMEOUT 10)
        add_executable(libretro_audio_tests tests/tetracheilostoma/libretro/audio_tests.c)
        target_link_libraries(libretro_audio_tests PRIVATE thumbulator_native)
        add_test(NAME libretro_audio COMMAND libretro_audio_tests)
        set_tests_properties(libretro_audio PROPERTIES TIMEOUT 10)
        add_executable(native_game_tests tests/tetracheilostoma/runtime/1nvader_sprites_tests.c)
        target_link_libraries(native_game_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_1NVADER_SOURCE "" CACHE FILEPATH "Optional local 1nvader game source for compatibility testing")
        if(THUMBULATOR_1NVADER_SOURCE)
            add_test(NAME native_1nvader_sprites COMMAND native_game_tests "${THUMBULATOR_1NVADER_SOURCE}")
        endif()
        add_executable(native_1nvader_tests tests/tetracheilostoma/runtime/1nvader_tests.c)
        target_link_libraries(native_1nvader_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_FONT_FILE "" CACHE FILEPATH "Optional local 5x7 font for game compatibility testing")
        if(THUMBULATOR_1NVADER_SOURCE AND THUMBULATOR_FONT_FILE)
            add_test(NAME native_1nvader_game COMMAND native_1nvader_tests
                     "${THUMBULATOR_1NVADER_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(native_1nvader_game PROPERTIES TIMEOUT 10)
            if(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL)
                add_test(NAME libretro_core_1nvader_game COMMAND libretro_core_tests
                         $<TARGET_FILE:thumbulator_native_worker>
                         "${THUMBULATOR_1NVADER_SOURCE}" "${THUMBULATOR_FONT_FILE}" 1nvader)
                set_tests_properties(libretro_core_1nvader_game PROPERTIES TIMEOUT 10)
            endif()
        endif()
        add_executable(native_magic8ball_tests tests/tetracheilostoma/runtime/magic8ball_tests.c)
        target_link_libraries(native_magic8ball_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_MAGIC8BALL_SOURCE "" CACHE FILEPATH "Optional local Magic8Ball source for compatibility testing")
        if(THUMBULATOR_MAGIC8BALL_SOURCE)
            if(THUMBULATOR_FONT_FILE)
                add_test(NAME native_magic8ball_game COMMAND native_magic8ball_tests
                         "${THUMBULATOR_MAGIC8BALL_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            else()
                add_test(NAME native_magic8ball_game COMMAND native_magic8ball_tests "${THUMBULATOR_MAGIC8BALL_SOURCE}")
            endif()
            add_executable(native_tinycalc_tests tests/tetracheilostoma/runtime/tinycalc_tests.c)
            target_link_libraries(native_tinycalc_tests PRIVATE thumbulator_native)
            set(THUMBULATOR_TINYCALC_SOURCE "" CACHE FILEPATH "Optional local TinyCalc source for compatibility testing")
            set(THUMBULATOR_FONT8_FILE "" CACHE FILEPATH "Optional local 8x8 font for game compatibility testing")
            if(THUMBULATOR_TINYCALC_SOURCE AND THUMBULATOR_FONT_FILE AND THUMBULATOR_FONT8_FILE)
                add_test(NAME native_tinycalc_game COMMAND native_tinycalc_tests
                         "${THUMBULATOR_TINYCALC_SOURCE}" "${THUMBULATOR_FONT_FILE}" "${THUMBULATOR_FONT8_FILE}")
                set_tests_properties(native_tinycalc_game PROPERTIES TIMEOUT 10)
            endif()
            set_tests_properties(native_magic8ball_game PROPERTIES TIMEOUT 10)
        endif()
        add_executable(native_coin_tests tests/tetracheilostoma/runtime/coinflip_assets_tests.c)
        target_link_libraries(native_coin_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_COIN_FILE "" CACHE FILEPATH "Optional local Coinflip sprite asset for compatibility testing")
        if(THUMBULATOR_COIN_FILE)
            add_test(NAME native_coin_sprites COMMAND native_coin_tests)
            set_tests_properties(native_coin_sprites PROPERTIES ENVIRONMENT "THUMBULATOR_COIN_FILE=${THUMBULATOR_COIN_FILE}")
        endif()
        add_executable(native_fifteen_tests tests/tetracheilostoma/runtime/fifteen_tests.c)
        target_link_libraries(native_fifteen_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_FIFTEEN_SOURCE "" CACHE FILEPATH "Optional local Fifteen game source for compatibility testing")
        if(THUMBULATOR_FIFTEEN_SOURCE AND THUMBULATOR_FONT_FILE)
            if(THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL)
                add_test(NAME libretro_core_fifteen_game COMMAND libretro_core_tests
                         $<TARGET_FILE:thumbulator_native_worker>
                         "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
                set_tests_properties(libretro_core_fifteen_game PROPERTIES TIMEOUT 10)
            endif()
            add_test(NAME native_fifteen_game COMMAND native_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(native_fifteen_game PROPERTIES TIMEOUT 10)
            add_executable(libretro_fifteen_tests tests/tetracheilostoma/libretro/fifteen_tests.c)
            target_link_libraries(libretro_fifteen_tests PRIVATE thumbulator_native)
            add_test(NAME libretro_fifteen_game COMMAND libretro_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(libretro_fifteen_game PROPERTIES TIMEOUT 10)
            add_executable(libretro_process_fifteen_tests tests/tetracheilostoma/libretro/process_fifteen_tests.c)
            target_link_libraries(libretro_process_fifteen_tests PRIVATE thumbulator_frontend)
            add_test(NAME libretro_process_fifteen_game COMMAND libretro_process_fifteen_tests
                     $<TARGET_FILE:thumbulator_native_worker>
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(libretro_process_fifteen_game PROPERTIES TIMEOUT 10)
        endif()
    endif()
endif()
