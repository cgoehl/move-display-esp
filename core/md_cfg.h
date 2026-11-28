/*
 * The settings file `move-display.cfg` (docs/CONCEPT.md, "Settings").
 * Plain `key = value` lines; parsing is pure so it is tested on the PC.
 */
#ifndef MD_CFG_H
#define MD_CFG_H

#include <stddef.h>
#include <stdint.h>

#include "md_ssh.h"

#define MD_CFG_FILE "move-display.cfg"
#define MD_CFG_MAX_BYTES 4096

struct md_cfg {
    char ssid[33]; /* 802.11: at most 32 bytes */
    char pass[65]; /* WPA: 8..63 characters or 64 hex digits; empty: open */
    char host[64]; /* mDNS name or IPv4 literal */
    int rotation;  /* 0 or 180 (default) */
    uint32_t fg;   /* 0xRRGGBB */
    uint32_t bg;
    int brightness;     /* 1..100, as seen (md_light) */
    int dim_after_s;    /* 0 = never */
    int dim_brightness; /* 0..100, same scale */
    int ap_after_s;     /* no network this long: AP move-disp (0 = never) */
    struct md_hostkey host_key; /* pinned Move ssh host key; len 0: trust on first use */
};

void md_cfg_defaults(struct md_cfg *c);

/*
 * Parses `text` (not NUL-terminated, `len` bytes) over the defaults already
 * in *c. Returns 0 on success; the 1-based line number of the first bad
 * line; or MD_CFG_ERR_NO_SSID if the file has no ssid. On error `err` holds
 * a short message for the status screen (at most 21 characters fit a line).
 */
int md_cfg_parse(struct md_cfg *c, const char *text, size_t len, char *err, size_t err_len);

#define MD_CFG_ERR_NO_SSID (-1)

#endif
