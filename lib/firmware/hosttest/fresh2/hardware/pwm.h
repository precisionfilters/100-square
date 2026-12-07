// fresh2 host-test stand-in for the Pico SDK's hardware/pwm.h (the functions the
// fresh2 firmware uses, real SDK signatures). Bodies are in test_fresh2.c.
#ifndef FRESH2_STUB_PWM_H
#define FRESH2_STUB_PWM_H
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
uint pwm_gpio_to_slice_num(uint gpio);
void pwm_set_clkdiv(uint slice_num, float divider);
void pwm_set_wrap(uint slice_num, uint16_t wrap);
void pwm_set_gpio_level(uint gpio, uint16_t level);
void pwm_set_enabled(uint slice_num, bool enabled);
#endif
