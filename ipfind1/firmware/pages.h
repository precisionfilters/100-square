// pages: the 20x4 screens, drawn from the sniff state. Plain C, host-tested.
//
//   page 0      the chassis (the primary host): IP + source, gateway, name, MAC
//   then        its details: every address and where it came from, mask, the
//               addresses it ARPs for, full name, VLAN, frames (4 lines a page)
//   then        the same two for each other host seen (on a switch)
//   last        status: link, battery / USB, charging, firmware, frames
// With nothing heard yet, page 0 is "No Ethernet link" or "Listening".
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "sniff.h"

#define PAGE_COLS 20
#define PAGE_ROWS 4

enum chg { CHG_NONE, CHG_CHARGING, CHG_DONE, CHG_NO_CELL };

struct view {
    bool link, link_100;
    uint32_t listen_s;   // seconds since the last clear
    uint32_t now_ms;     // the clock sniff_frame() was given
    bool usb;            // VBUS present
    float vsys;          // volts
    enum chg chg;
    bool blink;          // toggles once a second: low-battery warning
    const char *fw;
};

#define BAT_DIODE_V 0.30f   // D1 1N5819 at about 200 mA: cell = VSYS + this
#define BAT_LOW_V 3.30f     // warn below this (the cell's own cut-off is about 2.5 V)

// Draws page `page` (taken modulo the page count) into out, space padded
// and NUL terminated; returns the page count.
int page_draw(const struct sniff *s, const struct view *v, int page, char out[PAGE_ROWS][PAGE_COLS + 1]);
