// ui2 host-test copy of ../stubs/pico/stdlib.h, extended (run_tests.sh puts
// -I ui2 first). Keep the shared declarations identical to the stub's.
#ifndef UI2_STUB_PICO_STDLIB_H
#define UI2_STUB_PICO_STDLIB_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
typedef unsigned int uint;
typedef uint64_t absolute_time_t;
#define GPIO_OUT 1
#define GPIO_IN 0
#define PICO_ERROR_TIMEOUT (-1)
#define PICO_ERROR_GENERIC (-2)
#define PICO_DEFAULT_LED_PIN 25
void gpio_init(uint); void gpio_put(uint, bool); void gpio_set_dir(uint, bool);
bool gpio_get(uint); void gpio_pull_down(uint);
absolute_time_t get_absolute_time(void); uint32_t to_ms_since_boot(absolute_time_t);
int getchar_timeout_us(uint32_t); bool stdio_init_all(void); bool stdio_usb_connected(void);
// hardware/timer.h, pico/time.h
void busy_wait_us(uint64_t); void sleep_ms(uint32_t);
#endif
#ifndef STUB_MB_EXTRA
#define STUB_MB_EXTRA
#define __isr
void gpio_pull_up(uint); uint32_t time_us_32(void); void sleep_us(uint64_t);
#endif
