// bat1 host-test copy of ../../stubs/pico/stdlib.h, extended with what the
// bat1 firmware needs (time_us_64, gpio_set_function). Found first via -I bat1.
#ifndef BAT1_STUB_STDLIB_H
#define BAT1_STUB_STDLIB_H
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
typedef unsigned int uint;
typedef uint64_t absolute_time_t;
#define GPIO_OUT 1
#define GPIO_IN 0
#define PICO_ERROR_TIMEOUT (-1)
#define PICO_ERROR_GENERIC (-1)
#define PICO_DEFAULT_LED_PIN 25
#define GPIO_FUNC_I2C 3
void gpio_init(uint); void gpio_put(uint, bool); void gpio_set_dir(uint, bool);
bool gpio_get(uint); void gpio_pull_down(uint);
void gpio_set_function(uint, int);
absolute_time_t get_absolute_time(void); uint32_t to_ms_since_boot(absolute_time_t);
int getchar_timeout_us(uint32_t); bool stdio_init_all(void); bool stdio_usb_connected(void);
uint64_t time_us_64(void);
#ifndef STUB_MB_EXTRA
#define STUB_MB_EXTRA
#define __isr
void gpio_pull_up(uint); uint32_t time_us_32(void); void sleep_us(uint64_t);
#endif
#endif
