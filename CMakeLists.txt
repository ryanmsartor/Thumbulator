cmake_minimum_required(VERSION 3.16)
project(thumbulator LANGUAGES C)

add_library(thumbulator_core STATIC src/core/rp2040.c src/core/rp2040_cpu.c src/core/rp2040_exception.c src/core/rp2040_ssi.c src/core/rp2040_flash.c src/core/rp2040_divider.c src/core/rp2040_pio.c src/core/rp2040_gpio.c src/core/rp2040_spi.c src/core/rp2040_timer.c src/thumby/firmware.c src/thumby/display.c src/thumby/framebuffer.c src/thumby/tone.c src/devices/ssd1306.c)
target_include_directories(thumbulator_core PUBLIC src/core src/thumby src/devices)
target_compile_features(thumbulator_core PUBLIC c_std_11)

option(THUMBULATOR_NATIVE_DEV "Build the experimental host MicroPython development runtime" OFF)
if(THUMBULATOR_NATIVE_DEV)
    if(NOT UNIX OR CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "The experimental MicroPython development runtime requires a native Unix build")
    endif()
    find_program(THUMBULATOR_MAKE NAMES gmake make)
    if(NOT THUMBULATOR_MAKE)
        message(FATAL_ERROR "GNU Make is required for the MicroPython development runtime")
    endif()
    find_package(Threads REQUIRED)
    set(THUMBULATOR_SPRITE_SOURCE "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/CoreThumbyFiles/lib/thumbySprite.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${THUMBULATOR_SPRITE_SOURCE}")
    file(READ "${THUMBULATOR_SPRITE_SOURCE}" THUMBULATOR_SPRITE_CODE)
    string(REPLACE "    @micropython.native\n" "" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\\" "\\\\" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\"" "\\\"" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    string(REPLACE "\n" "\\n\"\n\"" THUMBULATOR_SPRITE_CODE "${THUMBULATOR_SPRITE_CODE}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/native_sprite_source.h"
         "static const char thumbulator_sprite_source[] =\n\"${THUMBULATOR_SPRITE_CODE}\";\n")
    set(THUMBULATOR_MP_BUILD "${CMAKE_CURRENT_BINARY_DIR}/micropython-native-safe")
    set(THUMBULATOR_MP_EXE "${THUMBULATOR_MP_BUILD}/micropython")
    set(THUMBULATOR_MP_LIB "${THUMBULATOR_MP_BUILD}/libmicropython.a")
    add_custom_target(micropython_native ALL
        COMMAND "${THUMBULATOR_MAKE}" -C "${PROJECT_SOURCE_DIR}/deps/micropython/ports/unix"
                VARIANT=standard "VARIANT_DIR=${PROJECT_SOURCE_DIR}/src/native/variant"
                "BUILD=${THUMBULATOR_MP_BUILD}" "PROG=${THUMBULATOR_MP_EXE}"
                "CC=${CMAKE_C_COMPILER}" "AR=${CMAKE_AR}" FROZEN_MANIFEST=
                MICROPY_PY_BTREE=0 MICROPY_PY_FFI=0 MICROPY_PY_USSL=0
                MICROPY_PY_SOCKET=0 MICROPY_PY_THREAD=0 MICROPY_PY_TERMIOS=0
                MICROPY_USE_READLINE=0 "USER_C_MODULES=${PROJECT_SOURCE_DIR}/src/native/usermods"
                "CFLAGS_EXTRA=-DMICROPY_NLR_SETJMP=1 -include ${PROJECT_SOURCE_DIR}/src/native/usermods/vm_hook/vm_hook.h"
                "CWARN=-Wall -Wextra -Wno-unused-parameter"
                "LIBMICROPYTHON=${THUMBULATOR_MP_LIB}" all lib
        BYPRODUCTS "${THUMBULATOR_MP_EXE}" "${THUMBULATOR_MP_LIB}"
        VERBATIM)
    add_library(thumbulator_native STATIC src/native/runtime.c src/native/display.c src/native/buttons.c src/native/audio.c src/native/sprite.c src/native/font_assets.c
                src/native/session.c src/native/mixer.c src/libretro/input.c src/libretro/bridge.c src/libretro/audio_bridge.c)
    add_dependencies(thumbulator_native micropython_native)
    target_include_directories(thumbulator_native PUBLIC src/native src/thumby src/libretro PRIVATE
        deps/micropython deps/micropython/ports/unix
        src/native/variant "${THUMBULATOR_MP_BUILD}" "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(thumbulator_native PRIVATE UNIX MICROPY_NLR_SETJMP=1)
    target_compile_features(thumbulator_native PUBLIC c_std_11)
    target_link_libraries(thumbulator_native PUBLIC thumbulator_core "${THUMBULATOR_MP_LIB}" Threads::Threads m)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(tone_tests tests/tone_tests.c)
    target_link_libraries(tone_tests PRIVATE thumbulator_core)
    add_test(NAME tone_unit COMMAND tone_tests)
    add_executable(rp2040_tests tests/rp2040_tests.c)
    target_link_libraries(rp2040_tests PRIVATE thumbulator_core)
    add_test(NAME rp2040_unit COMMAND rp2040_tests)
    add_test(NAME rp2040_bootrom
             COMMAND rp2040_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
    if(THUMBULATOR_NATIVE_DEV)
        add_test(NAME native_runtime_smoke COMMAND "${THUMBULATOR_MP_EXE}" -c
                 "print('Thumbulator native MicroPython')")
        set_tests_properties(native_runtime_smoke PROPERTIES
                             PASS_REGULAR_EXPRESSION "Thumbulator native MicroPython")
        add_executable(native_tests tests/native_tests.c)
        target_link_libraries(native_tests PRIVATE thumbulator_native)
        add_test(NAME native_embed COMMAND native_tests)
        add_executable(native_session_tests tests/native_session_tests.c)
        target_link_libraries(native_session_tests PRIVATE thumbulator_native)
        add_test(NAME native_session COMMAND native_session_tests)
        set_tests_properties(native_session PROPERTIES TIMEOUT 10)
        add_executable(native_mixer_tests tests/native_mixer_tests.c)
        target_link_libraries(native_mixer_tests PRIVATE thumbulator_native)
        add_test(NAME native_mixer COMMAND native_mixer_tests)
        set_tests_properties(native_mixer PROPERTIES TIMEOUT 10)
        add_executable(libretro_input_tests tests/libretro_input_tests.c)
        target_link_libraries(libretro_input_tests PRIVATE thumbulator_native)
        add_test(NAME libretro_input COMMAND libretro_input_tests)
        add_executable(libretro_bridge_tests tests/libretro_bridge_tests.c)
        target_link_libraries(libretro_bridge_tests PRIVATE thumbulator_native)
        add_test(NAME libretro_bridge COMMAND libretro_bridge_tests)
        set_tests_properties(libretro_bridge PROPERTIES TIMEOUT 10)
        add_executable(libretro_audio_tests tests/libretro_audio_tests.c)
        target_link_libraries(libretro_audio_tests PRIVATE thumbulator_native)
        add_test(NAME libretro_audio COMMAND libretro_audio_tests)
        set_tests_properties(libretro_audio PROPERTIES TIMEOUT 10)
        add_executable(native_game_tests tests/native_game_tests.c)
        target_link_libraries(native_game_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_1NVADER_SOURCE "" CACHE FILEPATH "Optional local 1nvader game source for compatibility testing")
        if(THUMBULATOR_1NVADER_SOURCE)
            add_test(NAME native_1nvader_sprites COMMAND native_game_tests "${THUMBULATOR_1NVADER_SOURCE}")
        endif()
        add_executable(native_1nvader_tests tests/native_1nvader_tests.c)
        target_link_libraries(native_1nvader_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_FONT_FILE "" CACHE FILEPATH "Optional local 5x7 font for game compatibility testing")
        if(THUMBULATOR_1NVADER_SOURCE AND THUMBULATOR_FONT_FILE)
            add_test(NAME native_1nvader_game COMMAND native_1nvader_tests
                     "${THUMBULATOR_1NVADER_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(native_1nvader_game PROPERTIES TIMEOUT 10)
        endif()
        add_executable(native_magic8ball_tests tests/native_magic8ball_tests.c)
        target_link_libraries(native_magic8ball_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_MAGIC8BALL_SOURCE "" CACHE FILEPATH "Optional local Magic8Ball source for compatibility testing")
        if(THUMBULATOR_MAGIC8BALL_SOURCE)
            if(THUMBULATOR_FONT_FILE)
                add_test(NAME native_magic8ball_game COMMAND native_magic8ball_tests
                         "${THUMBULATOR_MAGIC8BALL_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            else()
                add_test(NAME native_magic8ball_game COMMAND native_magic8ball_tests "${THUMBULATOR_MAGIC8BALL_SOURCE}")
            endif()
            add_executable(native_tinycalc_tests tests/native_tinycalc_tests.c)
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
        add_executable(native_coin_tests tests/native_coin_tests.c)
        target_link_libraries(native_coin_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_COIN_FILE "" CACHE FILEPATH "Optional local Coinflip sprite asset for compatibility testing")
        if(THUMBULATOR_COIN_FILE)
            add_test(NAME native_coin_sprites COMMAND native_coin_tests)
            set_tests_properties(native_coin_sprites PROPERTIES ENVIRONMENT "THUMBULATOR_COIN_FILE=${THUMBULATOR_COIN_FILE}")
        endif()
        add_executable(native_fifteen_tests tests/native_fifteen_tests.c)
        target_link_libraries(native_fifteen_tests PRIVATE thumbulator_native)
        set(THUMBULATOR_FIFTEEN_SOURCE "" CACHE FILEPATH "Optional local Fifteen game source for compatibility testing")
        if(THUMBULATOR_FIFTEEN_SOURCE AND THUMBULATOR_FONT_FILE)
            add_test(NAME native_fifteen_game COMMAND native_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(native_fifteen_game PROPERTIES TIMEOUT 10)
            add_executable(libretro_fifteen_tests tests/libretro_fifteen_tests.c)
            target_link_libraries(libretro_fifteen_tests PRIVATE thumbulator_native)
            add_test(NAME libretro_fifteen_game COMMAND libretro_fifteen_tests
                     "${THUMBULATOR_FIFTEEN_SOURCE}" "${THUMBULATOR_FONT_FILE}")
            set_tests_properties(libretro_fifteen_game PROPERTIES TIMEOUT 10)
        endif()
    endif()
endif()
