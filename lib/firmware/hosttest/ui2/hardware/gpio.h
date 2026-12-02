// ui2 host test: hardware/gpio.h extras on top of pico/stdlib.h
#ifndef UI2_STUB_GPIO_H
#define UI2_STUB_GPIO_H
#include "pico/stdlib.h"
typedef enum gpio_function {
    GPIO_FUNC_SPI = 1, GPIO_FUNC_UART = 2, GPIO_FUNC_I2C = 3, GPIO_FUNC_PWM = 4,
    GPIO_FUNC_SIO = 5, GPIO_FUNC_PIO0 = 6, GPIO_FUNC_NULL = 0x1f
} gpio_function_t;
enum gpio_irq_level {
    GPIO_IRQ_LEVEL_LOW = 0x1u, GPIO_IRQ_LEVEL_HIGH = 0x2u,
    GPIO_IRQ_EDGE_FALL = 0x4u, GPIO_IRQ_EDGE_RISE = 0x8u
};
enum gpio_slew_rate { GPIO_SLEW_RATE_SLOW = 0, GPIO_SLEW_RATE_FAST = 1 };
enum gpio_drive_strength {
    GPIO_DRIVE_STRENGTH_2MA = 0, GPIO_DRIVE_STRENGTH_4MA = 1,
    GPIO_DRIVE_STRENGTH_8MA = 2, GPIO_DRIVE_STRENGTH_12MA = 3
};
typedef void (*gpio_irq_callback_t)(uint gpio, uint32_t event_mask);
void gpio_set_function(uint gpio, gpio_function_t fn);
void gpio_set_slew_rate(uint gpio, enum gpio_slew_rate slew);
void gpio_set_drive_strength(uint gpio, enum gpio_drive_strength drive);
void gpio_set_irq_enabled_with_callback(uint gpio, uint32_t event_mask, bool enabled, gpio_irq_callback_t callback);
void gpio_set_irq_enabled(uint gpio, uint32_t event_mask, bool enabled);
#endif
