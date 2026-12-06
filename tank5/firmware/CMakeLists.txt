cmake_minimum_required(VERSION 3.13)

# Needs the Raspberry Pi Pico SDK. The VS Code "Raspberry Pi Pico" extension
# sets this up; otherwise point PICO_SDK_PATH at a pico-sdk checkout.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
set(PICO_BOARD pico CACHE STRING "Board type")   # use pico_w for a Pico W
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(tank5 C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# RS485 / Modbus RTU code shared by the series' Pico boards
set(SERIES_FW ${CMAKE_CURRENT_LIST_DIR}/../../lib/firmware)

add_executable(tank5 main.c ${SERIES_FW}/modbus_rtu.c)
target_include_directories(tank5 PRIVATE ${SERIES_FW})
pico_generate_pio_header(tank5 ${SERIES_FW}/rs485_uart.pio)
target_link_libraries(tank5 pico_stdlib hardware_pio hardware_flash hardware_watchdog
    hardware_adc hardware_i2c hardware_spi)

# USB serial only, and a recognisable name in Device Manager / list_ports
pico_enable_stdio_usb(tank5 1)
pico_enable_stdio_uart(tank5 0)
target_compile_definitions(tank5 PRIVATE
    USBD_PRODUCT="TANK5"
    PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=0)

pico_add_extra_outputs(tank5)   # produces tank5.uf2 to drag onto the Pico
