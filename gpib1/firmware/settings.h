// gpib1 settings: kept in the last flash sector, changed over the USB console.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { MODE_AUTO, MODE_SCPI, MODE_HPIB, MODE_3458 };

struct settings {
    uint32_t magic;
    uint8_t ip[4], mask[4], gw[4];
    uint8_t addr;          // instrument address, 0 = find it
    uint8_t mode;          // MODE_*: what the instrument is, MODE_AUTO = ask it
    uint8_t pad[2];
    uint32_t timeout_ms;   // per byte on the bus (a long measurement holds the first one)
    char idn[64];          // 3458A *IDN? reply, "" = built from ID? and REV?
    uint32_t crc;
};

void settings_default(struct settings *s);
bool settings_valid(const struct settings *s);   // magic and CRC
void settings_seal(struct settings *s);          // set the CRC before saving
void settings_show(const struct settings *s, char *out, size_t max);

// A console line. Returns SET_CHANGED (out = "OK"), SET_SHOW (out = the
// settings), SET_ERR (out = why) or SET_NOT (not a settings command; out empty).
enum { SET_NOT, SET_CHANGED, SET_SHOW, SET_ERR };
int settings_cmd(struct settings *s, const char *line, char *out, size_t max);
