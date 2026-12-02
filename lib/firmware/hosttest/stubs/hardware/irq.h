#include <stdbool.h>
#define PIO0_IRQ_0 7
void irq_set_exclusive_handler(unsigned, void (*)(void)); void irq_set_enabled(unsigned, bool);
