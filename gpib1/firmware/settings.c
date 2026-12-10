// gpib1 settings (see settings.h). Pure C: no Pico SDK, host-tested.
#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SET_MAGIC 0x47504231u   // "GPB1"

static const char *const MODE_NAME[] = {"auto", "scpi", "hpib", "3458"};

static uint32_t crc32(const void *p, size_t n) {
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

void settings_default(struct settings *s) {
    memset(s, 0, sizeof *s);
    s->magic = SET_MAGIC;
    const uint8_t ip[4] = {192, 168, 1, 200}, mask[4] = {255, 255, 255, 0}, gw[4] = {192, 168, 1, 1};
    memcpy(s->ip, ip, 4);
    memcpy(s->mask, mask, 4);
    memcpy(s->gw, gw, 4);
    s->addr = 0;
    s->mode = MODE_AUTO;
    s->timeout_ms = 10000;
    settings_seal(s);
}

void settings_seal(struct settings *s) { s->crc = crc32(s, offsetof(struct settings, crc)); }

bool settings_valid(const struct settings *s) {
    return s->magic == SET_MAGIC && s->crc == crc32(s, offsetof(struct settings, crc)) &&
           s->addr <= 30 && s->mode <= MODE_3458 && memchr(s->idn, 0, sizeof s->idn);
}

void settings_show(const struct settings *s, char *out, size_t max) {
    char a[8];
    if (s->addr) snprintf(a, sizeof a, "%u", s->addr);
    else strcpy(a, "auto");
    snprintf(out, max,
             "ip %u.%u.%u.%u\nmask %u.%u.%u.%u\ngw %u.%u.%u.%u\naddr %s\nmode %s\ntimeout %lu\nidn %s\n",
             s->ip[0], s->ip[1], s->ip[2], s->ip[3], s->mask[0], s->mask[1], s->mask[2], s->mask[3],
             s->gw[0], s->gw[1], s->gw[2], s->gw[3], a, MODE_NAME[s->mode],
             (unsigned long)s->timeout_ms, s->idn[0] ? s->idn : "(from the meter)");
}

static bool parse_ip(const char *p, uint8_t ip[4]) {
    unsigned v[4];
    char extra;
    if (sscanf(p, "%u.%u.%u.%u%c", &v[0], &v[1], &v[2], &v[3], &extra) != 4) return false;
    for (int k = 0; k < 4; k++) {
        if (v[k] > 255) return false;
        ip[k] = (uint8_t)v[k];
    }
    return true;
}

static bool word_is(const char *w, size_t n, const char *name) {
    if (strlen(name) != n) return false;
    for (size_t k = 0; k < n; k++)
        if (tolower((unsigned char)w[k]) != name[k]) return false;
    return true;
}

int settings_cmd(struct settings *s, const char *line, char *out, size_t max) {
    out[0] = 0;
    while (isspace((unsigned char)*line)) line++;
    const char *w = line;
    while (*line && !isspace((unsigned char)*line)) line++;
    size_t wn = (size_t)(line - w);
    while (isspace((unsigned char)*line)) line++;
    char arg[80];
    snprintf(arg, sizeof arg, "%s", line);
    for (size_t n = strlen(arg); n && isspace((unsigned char)arg[n - 1]);) arg[--n] = 0;

    if (word_is(w, wn, "show")) {
        settings_show(s, out, max);
        return SET_SHOW;
    }
    uint8_t ip[4];
    uint8_t *dst = word_is(w, wn, "ip") ? s->ip : word_is(w, wn, "mask") ? s->mask
                 : word_is(w, wn, "gw") ? s->gw : NULL;
    if (dst) {
        if (!parse_ip(arg, ip)) {
            snprintf(out, max, "ERR want a.b.c.d");
            return SET_ERR;
        }
        memcpy(dst, ip, 4);
    } else if (word_is(w, wn, "addr")) {
        char *end;
        long a = strtol(arg, &end, 10);
        if (word_is(arg, strlen(arg), "auto")) s->addr = 0;
        else if (end != arg && !*end && a >= 1 && a <= 30) s->addr = (uint8_t)a;
        else {
            snprintf(out, max, "ERR addr auto or 1-30");
            return SET_ERR;
        }
    } else if (word_is(w, wn, "mode")) {
        int m = -1;
        for (int k = 0; k <= MODE_3458; k++)
            if (word_is(arg, strlen(arg), MODE_NAME[k])) m = k;
        if (m < 0) {
            snprintf(out, max, "ERR mode auto, scpi, hpib or 3458");
            return SET_ERR;
        }
        s->mode = (uint8_t)m;
    } else if (word_is(w, wn, "timeout")) {
        char *end;
        long t = strtol(arg, &end, 10);
        if (end == arg || *end || t < 100 || t > 600000) {
            snprintf(out, max, "ERR timeout 100-600000 ms");
            return SET_ERR;
        }
        s->timeout_ms = (uint32_t)t;
    } else if (word_is(w, wn, "idn")) {
        if (strlen(arg) >= sizeof s->idn) {
            snprintf(out, max, "ERR idn up to %u characters", (unsigned)sizeof s->idn - 1);
            return SET_ERR;
        }
        strcpy(s->idn, arg);
    } else if (word_is(w, wn, "defaults")) {
        settings_default(s);
    } else {
        return SET_NOT;
    }
    settings_seal(s);
    snprintf(out, max, "OK");
    return SET_CHANGED;
}
