cmake_minimum_required(VERSION 3.13)

# Needs the Raspberry Pi Pico SDK (2.x, for the RP2350). The VS Code
# "Raspberry Pi Pico" extension sets this up; otherwise point PICO_SDK_PATH at
# a pico-sdk checkout.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
# The W5500-EVB-Pico2 has the same RP2350, flash (2 MB) and W5x00 pins
# (GP16-21) as the W5100S-EVB-Pico2 the SDK has a board file for.
set(PICO_BOARD wiznet_w5100s_evb_pico2 CACHE STRING "Board type")
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(ipfind1 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# WIZnet ioLibrary, W5500 part only (ioLibrary/README.md)
set(WIZ ${CMAKE_CURRENT_LIST_DIR}/ioLibrary)

add_executable(ipfind1 main.c sniff.c pages.c
    ${WIZ}/socket.c ${WIZ}/wizchip_conf.c ${WIZ}/W5500/w5500.c)
target_include_directories(ipfind1 PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${WIZ} ${WIZ}/W5500)
target_link_libraries(ipfind1 pico_stdlib pico_unique_id hardware_spi hardware_watchdog hardware_adc)

# USB serial only (GP0 / GP1 are free, but nothing is wired to them)
pico_enable_stdio_usb(ipfind1 1)
pico_enable_stdio_uart(ipfind1 0)
target_compile_definitions(ipfind1 PRIVATE
    _WIZCHIP_=W5500
    USBD_PRODUCT="IPFIND1"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    # a host that holds the port open but stops reading: drop USB output after
    # 50 ms rather than stall the display and buttons
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)

pico_add_extra_outputs(ipfind1)   # produces ipfind1.uf2 to drag onto the Pico
