#include "hardware/pio.h"
static const pio_program_t rs485_tx_program = {10}, rs485_rx_program = {8};
static inline pio_sm_config rs485_tx_program_get_default_config(uint o) { (void)o; pio_sm_config c = {0}; return c; }
static inline pio_sm_config rs485_rx_program_get_default_config(uint o) { (void)o; pio_sm_config c = {0}; return c; }
