// dc3 host-test stand-in for the Pico SDK's hardware/i2c.h (the functions the
// dc3 firmware uses, real SDK signatures). Bodies are in test_dc3.c and vboard_dc3.c.
#ifndef DC3_STUB_I2C_H
#define DC3_STUB_I2C_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "pico/stdlib.h"
typedef struct i2c_inst i2c_inst_t;
extern i2c_inst_t *stub_i2c0;
#define i2c0 stub_i2c0
uint i2c_init(i2c_inst_t *i2c, uint baudrate);
int i2c_write_timeout_us(i2c_inst_t *i2c, uint8_t addr, const uint8_t *src, size_t len, bool nostop, uint timeout_us);
int i2c_read_timeout_us(i2c_inst_t *i2c, uint8_t addr, uint8_t *dst, size_t len, bool nostop, uint timeout_us);
int i2c_write_blocking(i2c_inst_t *i2c, uint8_t addr, const uint8_t *src, size_t len, bool nostop);
int i2c_read_blocking(i2c_inst_t *i2c, uint8_t addr, uint8_t *dst, size_t len, bool nostop);
#endif
