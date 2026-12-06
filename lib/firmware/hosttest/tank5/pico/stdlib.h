// tank5 host-test copy of ../../stubs/pico/stdlib.h (found first: run_tests.sh
// puts -I tank5 before -I stubs), plus the pico/time.h repeating timer that
// drives the probes and gpio_set_function for I2C0 / SPI0. Bodies are in
// test_tank5.c and sim_bus.c.
#pragma once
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
#define GPIO_FUNC_SPI 1
#define GPIO_FUNC_I2C 3
void gpio_init(uint); void gpio_put(uint, bool); void gpio_set_dir(uint, bool);
bool gpio_get(uint); void gpio_pull_down(uint);
void gpio_set_function(uint, int);
absolute_time_t get_absolute_time(void); uint32_t to_ms_since_boot(absolute_time_t);
int getchar_timeout_us(uint32_t); bool stdio_init_all(void); bool stdio_usb_connected(void);
#ifndef STUB_MB_EXTRA
#define STUB_MB_EXTRA
#define __isr
void gpio_pull_up(uint); uint32_t time_us_32(void); void sleep_us(uint64_t);
#endif

// pico/time.h: repeating timer (callback runs in the timer interrupt)
typedef struct repeating_timer repeating_timer_t;
typedef bool (*repeating_timer_callback_t)(repeating_timer_t *rt);
struct repeating_timer {
    int64_t delay_us;
    int32_t alarm_id;
    repeating_timer_callback_t callback;
    void *user_data;
};
bool add_repeating_timer_us(int64_t delay_us, repeating_timer_callback_t callback, void *user_data,
                            repeating_timer_t *out);
bool cancel_repeating_timer(repeating_timer_t *timer);
