// gpib1: what bridge.c shares with the 3458A translator (t3458.c).
#pragma once
#include "bridge.h"
#include "gpib.h"

extern const struct settings *g_set;
extern uint8_t bridge_esr;   // IEEE 488.2 event status register (the translator's *ESR?)

void out_str(const char *s);
void out_n(const char *s, size_t n);

void err_push(int code, const char *text);
bool err_pop(int *code, char *text, size_t max);
void err_clear(void);
int err_count(void);

uint32_t dev_tmo_us(void);
int dev_send(const char *cmd);                          // cmd + LF with EOI; errors queued
int dev_query(const char *cmd, char *reply, size_t max); // send, read to the end, trim
int dev_read_chunk(char *buf, size_t max, size_t *got, bool *ended);   // to EOI or LF
int dev_check(int r);                                   // queue the error for a gpib_* result

// 3458A translator
void t3458_attach(void);          // a 3458A was just found
void t3458_line(const char *line);
void t3458_local(void);           // !LOC: the meter free-runs again
