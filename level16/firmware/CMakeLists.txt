cmake_minimum_required(VERSION 3.13)

# Needs the Raspberry Pi Pico SDK. The VS Code "Raspberry Pi Pico" extension
# sets this up; otherwise point PICO_SDK_PATH at a pico-sdk checkout.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
set(PICO_BOARD pico CACHE STRING "Board type")   # use pico_w for a Pico W
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(level16 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# RS485 / Modbus RTU code shared by the series' Pico boards
set(SERIES_FW ${CMAKE_CURRENT_LIST_DIR}/../../lib/firmware)

add_executable(level16 main.c ${SERIES_FW}/modbus_rtu.c)
target_include_directories(level16 PRIVATE ${SERIES_FW})
pico_generate_pio_header(level16 ${SERIES_FW}/rs485_uart.pio)
target_link_libraries(level16 pico_stdlib hardware_pio hardware_flash hardware_watchdog hardware_adc)

# USB serial only, and a recognisable name in Device Manager / list_ports
pico_enable_stdio_usb(level16 1)
pico_enable_stdio_uart(level16 0)
target_compile_definitions(level16 PRIVATE
    USBD_PRODUCT="LEVEL16"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    # a host that holds the port open but stops reading: give up on USB output
    # after 50 ms, not the SDK's 500 ms, which is as long as the watchdog
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)

pico_add_extra_outputs(level16)   # produces level16.uf2 to drag onto the Pico
