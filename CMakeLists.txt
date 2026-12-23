cmake_minimum_required(VERSION 3.16)
project(thumbulator LANGUAGES C)

add_library(thumbulator_core STATIC src/core/rp2040.c src/core/rp2040_cpu.c src/core/rp2040_exception.c src/core/rp2040_ssi.c src/core/rp2040_flash.c src/core/rp2040_divider.c src/core/rp2040_pio.c src/core/rp2040_gpio.c src/core/rp2040_spi.c src/core/rp2040_timer.c src/thumby/firmware.c src/thumby/display.c src/devices/ssd1306.c)
target_include_directories(thumbulator_core PUBLIC src/core src/thumby src/devices)
target_compile_features(thumbulator_core PUBLIC c_std_11)

include(CTest)
if(BUILD_TESTING)
    add_executable(rp2040_tests tests/rp2040_tests.c)
    target_link_libraries(rp2040_tests PRIVATE thumbulator_core)
    add_test(NAME rp2040_unit COMMAND rp2040_tests)
    add_test(NAME rp2040_bootrom
             COMMAND rp2040_tests
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/bootrom.bin"
                     "${PROJECT_SOURCE_DIR}/deps/thumby-code-editor/ThumbyFirmware.uf2")
endif()
