cmake_minimum_required(VERSION 3.13)

# SG4 custom board (boards/sg4.h): RP2040, 12 MHz crystal, GD25Q16E flash,
# 131 MHz system clock.
set(PICO_PLATFORM rp2040)
set(PICO_BOARD sg4)
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)

# Needs PICO_SDK_PATH in the environment or on the command line (pico-sdk 2.x).
include(pico_sdk_import.cmake)

project(sg4_firmware C CXX ASM)
set(CMAKE_C_STANDARD 11)

pico_sdk_init()

add_executable(sg4-firmware
    src/main.c
    src/adc_hw.c
    src/sg4_logic.c
    src/usb_descriptors.c
)

target_include_directories(sg4-firmware PRIVATE src)
target_compile_options(sg4-firmware PRIVATE -Wall -Wextra)

target_link_libraries(sg4-firmware
    pico_stdlib
    pico_unique_id
    pico_bootrom
    hardware_spi
    hardware_dma
    hardware_clocks
    hardware_irq
    hardware_timer
    tinyusb_device
)

# The firmware talks to TinyUSB directly. No stdio on USB or UART.
pico_enable_stdio_usb(sg4-firmware 0)
pico_enable_stdio_uart(sg4-firmware 0)

pico_set_program_name(sg4-firmware "SG4 strain gauge interface")
pico_set_program_version(sg4-firmware "1.1.0")

# Makes sg4-firmware.uf2
pico_add_extra_outputs(sg4-firmware)
