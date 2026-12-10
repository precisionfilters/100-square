// gpib1: the pins the GPIB layer uses. main.c implements these for the Pico;
// the host test (lib/firmware/hosttest/test_gpib1.c) implements them over a
// simulated bus with simulated instruments.
//
// "Asserted" is the GPIB true state, a low pin on both sides of the
// SN75160B/SN75161B. Control lines are driven open-drain: asserted = output
// low, released = input, and RN3 (10k to 3V3) holds a released pin false.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// control lines, numbered as the GPIOs they're on (GP0..GP7)
enum { L_REN, L_IFC, L_NDAC, L_NRFD, L_DAV, L_EOI, L_ATN, L_SRQ };

void hal_te(bool talk);              // GP22 -> TE on U2 and U3: high = talk
void hal_assert(int line, bool on);  // drive a control line low, or release it
bool hal_read(int line);             // true = the pin is low (line asserted)
void hal_data_out(uint8_t b);        // drive DIO1-8 (TE high only); bit set = line true
void hal_data_in(void);              // DIO pins back to inputs
uint8_t hal_data_read(void);         // bit set = line true
uint32_t hal_us(void);               // free-running microseconds
void hal_delay_us(uint32_t us);
bool hal_idle(void);                 // called while waiting on the bus; true = give up now
void hal_activity(bool rx);          // a byte went out (rx false) or came in: TX / RX LEDs
