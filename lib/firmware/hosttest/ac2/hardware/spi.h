// ac2 host-test stand-in for the Pico SDK's hardware/spi.h (the functions the
// ac2 firmware uses, real SDK signatures). Bodies are in test_ac2.c / vboard_ac2.c.
#ifndef AC2_STUB_SPI_H
#define AC2_STUB_SPI_H
#include <stdint.h>
#include <stddef.h>
#include "pico/stdlib.h"
typedef struct spi_inst spi_inst_t;
extern spi_inst_t *stub_spi1;
#define spi1 stub_spi1
typedef enum { SPI_CPOL_0 = 0, SPI_CPOL_1 = 1 } spi_cpol_t;
typedef enum { SPI_CPHA_0 = 0, SPI_CPHA_1 = 1 } spi_cpha_t;
typedef enum { SPI_LSB_FIRST = 0, SPI_MSB_FIRST = 1 } spi_order_t;
uint spi_init(spi_inst_t *spi, uint baudrate);
void spi_set_format(spi_inst_t *spi, uint data_bits, spi_cpol_t cpol, spi_cpha_t cpha, spi_order_t order);
int spi_write_read_blocking(spi_inst_t *spi, const uint8_t *src, uint8_t *dst, size_t len);
#endif
