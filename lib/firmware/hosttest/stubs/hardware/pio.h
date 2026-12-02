#ifndef STUB_PIO_H
#define STUB_PIO_H
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
typedef struct pio_hw *PIO; extern PIO pio0_inst;
#define pio0 pio0_inst
typedef struct { int dummy; } pio_sm_config;
typedef struct pio_program { int len; } pio_program_t;
enum pio_interrupt_source { pis_sm0_rx_fifo_not_empty = 0, pis_sm0_tx_fifo_not_full = 4 };
enum pio_fifo_join { PIO_FIFO_JOIN_NONE, PIO_FIFO_JOIN_TX, PIO_FIFO_JOIN_RX };
enum pio_mov_status_type { STATUS_TX_LESSTHAN, STATUS_RX_LESSTHAN };
int pio_claim_unused_sm(PIO, bool); uint pio_add_program(PIO, const pio_program_t *);
void pio_sm_set_pins_with_mask(PIO, uint, uint32_t, uint32_t); void pio_sm_set_pindirs_with_mask(PIO, uint, uint32_t, uint32_t);
void pio_sm_set_consecutive_pindirs(PIO, uint, uint, uint, bool); void pio_gpio_init(PIO, uint);
void sm_config_set_out_shift(pio_sm_config *, bool, bool, uint); void sm_config_set_in_shift(pio_sm_config *, bool, bool, uint);
void sm_config_set_out_pins(pio_sm_config *, uint, uint); void sm_config_set_sideset_pins(pio_sm_config *, uint);
void sm_config_set_set_pins(pio_sm_config *, uint, uint); void sm_config_set_in_pins(pio_sm_config *, uint);
void sm_config_set_jmp_pin(pio_sm_config *, uint); void sm_config_set_fifo_join(pio_sm_config *, enum pio_fifo_join);
void sm_config_set_mov_status(pio_sm_config *, enum pio_mov_status_type, uint);
void pio_sm_init(PIO, uint, uint, const pio_sm_config *); void pio_sm_set_enabled(PIO, uint, bool);
void pio_sm_set_clkdiv(PIO, uint, float); void pio_sm_clkdiv_restart(PIO, uint);
bool pio_sm_is_rx_fifo_empty(PIO, uint); uint32_t pio_sm_get(PIO, uint);
bool pio_sm_is_tx_fifo_full(PIO, uint); bool pio_sm_is_tx_fifo_empty(PIO, uint); void pio_sm_put(PIO, uint, uint32_t);
void pio_set_irq0_source_enabled(PIO, enum pio_interrupt_source, bool);
#endif
