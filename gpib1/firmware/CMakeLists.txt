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

project(gpib1 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# WIZnet ioLibrary, W5500 part only (ioLibrary/README.md)
set(WIZ ${CMAKE_CURRENT_LIST_DIR}/ioLibrary)

add_executable(gpib1 main.c gpib.c bridge.c t3458.c settings.c
    ${WIZ}/socket.c ${WIZ}/wizchip_conf.c ${WIZ}/W5500/w5500.c)
target_include_directories(gpib1 PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${WIZ} ${WIZ}/W5500)
target_link_libraries(gpib1 pico_stdlib pico_unique_id hardware_spi hardware_flash
    hardware_watchdog hardware_adc)

# USB serial only (GP0/GP1 are REN/IFC, not a UART), and a recognisable name
pico_enable_stdio_usb(gpib1 1)
pico_enable_stdio_uart(gpib1 0)
target_compile_definitions(gpib1 PRIVATE
    _WIZCHIP_=W5500
    USBD_PRODUCT="GPIB1"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    # a host that holds the port open but stops reading: give up on USB output
    # after 50 ms rather than stall the bridge
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)

pico_add_extra_outputs(gpib1)   # produces gpib1.uf2 to drag onto the Pico
