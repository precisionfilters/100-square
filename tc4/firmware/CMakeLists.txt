cmake_minimum_required(VERSION 3.13)

# Needs the Raspberry Pi Pico SDK. The VS Code "Raspberry Pi Pico" extension
# sets this up; otherwise point PICO_SDK_PATH at a pico-sdk checkout.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
set(PICO_BOARD pico CACHE STRING "Board type")   # use pico_w for a Pico W
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(tc4 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# RS485 / Modbus RTU code shared with io16
set(SERIES_FW ${CMAKE_CURRENT_LIST_DIR}/../../lib/firmware)

add_executable(tc4 main.c ${SERIES_FW}/modbus_rtu.c)
target_include_directories(tc4 PRIVATE ${SERIES_FW})
pico_generate_pio_header(tc4 ${SERIES_FW}/rs485_uart.pio)
target_link_libraries(tc4 pico_stdlib hardware_spi hardware_pio hardware_flash hardware_watchdog)

# USB serial only, and a recognisable name in Device Manager / list_ports
pico_enable_stdio_usb(tc4 1)
pico_enable_stdio_uart(tc4 0)
target_compile_definitions(tc4 PRIVATE
    USBD_PRODUCT="TC4"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0
    # a host that holds the port open but stops reading: give up on USB output
    # after 50 ms, not the SDK's 500 ms, which is as long as the watchdog
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)

pico_add_extra_outputs(tc4)   # produces tc4.uf2 to drag onto the Pico
