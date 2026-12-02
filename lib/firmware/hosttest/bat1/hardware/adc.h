// bat1 host-test stand-in for the Pico SDK's hardware/adc.h. Bodies in test_bat1.c.
#ifndef BAT1_STUB_ADC_H
#define BAT1_STUB_ADC_H
#include <stdint.h>
void adc_init(void); void adc_gpio_init(unsigned); void adc_select_input(unsigned); uint16_t adc_read(void);
#endif
