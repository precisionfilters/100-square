cmake_minimum_required(VERSION 3.13)

# Needs the Raspberry Pi Pico SDK (2.x, for the RP2350). The VS Code
# "Raspberry Pi Pico" extension sets this up; otherwise point PICO_SDK_PATH at
# a pico-sdk checkout.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
# The W6100-EVB-Pico2 and W5500-EVB-Pico2 have the same RP2350, flash (2 MB)
# and Ethernet-chip pins (GP16-21) as the W5100S-EVB-Pico2 the SDK has a board
# file for.
set(PICO_BOARD wiznet_w5100s_evb_pico2 CACHE STRING "Board type")
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(ipfind1 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# Which module is fitted: W6100 (W6100-EVB-Pico2, the default) or W5500
# (W5500-EVB-Pico2). cmake -DIPFIND_CHIP=W5500 for the other one.
set(IPFIND_CHIP W6100 CACHE STRING "Ethernet chip on the module: W6100 or W5500")
set_property(CACHE IPFIND_CHIP PROPERTY STRINGS W6100 W5500)
if(NOT IPFIND_CHIP MATCHES "^(W6100|W5500)$")
    message(FATAL_ERROR "IPFIND_CHIP must be W6100 or W5500, not ${IPFIND_CHIP}")
endif()
message(STATUS "ipfind1: Ethernet chip ${IPFIND_CHIP}")

# WIZnet ioLibrary, W6100 and W5500 parts only (ioLibrary/README.md)
set(WIZ ${CMAKE_CURRENT_LIST_DIR}/ioLibrary)
string(TOLOWER ${IPFIND_CHIP} CHIP_LC)

add_executable(ipfind1 main.c sniff.c pages.c
    ${WIZ}/socket.c ${WIZ}/wizchip_conf.c ${WIZ}/${IPFIND_CHIP}/${CHIP_LC}.c)
target_include_directories(ipfind1 PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${WIZ} ${WIZ}/${IPFIND_CHIP})
target_link_libraries(ipfind1 pico_stdlib pico_unique_id hardware_spi hardware_watchdog hardware_adc)

# USB serial only (GP0 / GP1 are free, but nothing is wired to them)
pico_enable_stdio_usb(ipfind1 1)
pico_enable_stdio_uart(ipfind1 0)
target_compile_definitions(ipfind1 PRIVATE
    _WIZCHIP_=${IPFIND_CHIP}
    USBD_PRODUCT="IPFIND1"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    # a host that holds the port open but stops reading: drop USB output after
    # 50 ms rather than stall the display and buttons
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)

pico_add_extra_outputs(ipfind1)   # produces ipfind1.uf2 to drag onto the Pico
