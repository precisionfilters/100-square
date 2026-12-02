#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef struct spi_inst spi_inst_t; extern spi_inst_t *spi0_inst;
#define spi0 spi0_inst
#define GPIO_FUNC_SPI 1
#define SPI_CPOL_0 0
#define SPI_CPHA_0 0
#define SPI_MSB_FIRST 1
unsigned spi_init(spi_inst_t*, unsigned); void spi_set_format(spi_inst_t*, unsigned, int, int, int); void gpio_set_function(unsigned, int); int spi_read_blocking(spi_inst_t*, uint8_t, uint8_t*, size_t); void sleep_us(uint64_t);
