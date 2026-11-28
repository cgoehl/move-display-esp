#include "md_cfg.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void md_cfg_defaults(struct md_cfg *c)
{
    memset(c, 0, sizeof *c);
    strcpy(c->host, "move.local");
    c->rotation = 180;
    c->fg = 0xffffff;
    c->bg = 0x000000;
    c->brightness = 80;
    c->dim_after_s = 60;
    c->dim_brightness = 10;
    c->ap_after_s = 20;
}

static void set_err(char *err, size_t n, const char *msg)
{
    if (n) {
        snprintf(err, n, "%s", msg);
    }
}

/* Decimal integer in [lo, hi], the whole string. */
static int parse_int(const char *s, int lo, int hi, int *out)
{
    if (!*s) {
        return 0;
    }
    char *end;
    long v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi) {
        return 0;
    }
    *out = (int)v;
    return 1;
}

/* "#rrggbb" or "rrggbb". */
static int parse_colour(const char *s, uint32_t *out)
{
    if (*s == '#') {
        s++;
    }
    if (strlen(s) != 6) {
        return 0;
    }
    uint32_t v = 0;
    for (int i = 0; i < 6; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return 0;
        }
        v = v << 4 | (uint32_t)(isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower((unsigned char)s[i]) - 'a' + 10));
    }
    *out = v;
    return 1;
}

/* Hostname characters (RFC 1123 labels) or an IPv4 literal; no checks beyond that. */
static int host_ok(const char *s)
{
    if (!*s) {
        return 0;
    }
    for (; *s; s++) {
        if (!isalnum((unsigned char)*s) && *s != '-' && *s != '.') {
            return 0;
        }
    }
    return 1;
}

static int pass_ok(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || (n >= 8 && n <= 63)) {
        return 1;
    }
    if (n != 64) {
        return 0;
    }
    for (; *s; s++) {
        if (!isxdigit((unsigned char)*s)) {
            return 0;
        }
    }
    return 1;
}

static int copy_to(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        return 0;
    }
    memcpy(dst, src, n + 1);
    return 1;
}

/*
 * Splits one line (NUL-terminated, modified in place) into key and value.
 * Returns 1 for a setting, 0 for a blank or comment line, -1 on a syntax
 * error.
 */
static int split(char *line, char **key, char **val, const char **why)
{
    char *p = line;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (!*p || *p == '#') {
        return 0;
    }
    *key = p;
    while (*p && (isalnum((unsigned char)*p) || *p == '_')) {
        p++;
    }
    char *key_end = p;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p != '=' || key_end == *key) {
        *why = "expected key = value";
        return -1;
    }
    *key_end = '\0';
    p++;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == '"') {
        *val = ++p;
        while (*p && *p != '"') {
            p++;
        }
        if (*p != '"') {
            *why = "missing closing quote";
            return -1;
        }
        *p++ = '\0';
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p && *p != '#') {
            *why = "text after quote";
            return -1;
        }
        return 1;
    }
    /* Unquoted: a comment starts at a '#' after whitespace, so a value may
     * itself start with '#' (colours). */
    *val = p;
    while (*p && !((*p == ' ' || *p == '\t') && p[1] == '#')) {
        p++;
    }
    *p = '\0';
    while (p > *val && (p[-1] == ' ' || p[-1] == '\t')) {
        *--p = '\0';
    }
    return 1;
}

static const char *apply(struct md_cfg *c, const char *key, const char *val)
{
    int v;
    if (!strcmp(key, "ssid")) {
        if (!*val || !copy_to(c->ssid, sizeof c->ssid, val)) {
            return "ssid: 1..32 bytes";
        }
    } else if (!strcmp(key, "pass")) {
        if (!pass_ok(val) || !copy_to(c->pass, sizeof c->pass, val)) {
            return "pass: 8..63 chars";
        }
    } else if (!strcmp(key, "host")) {
        if (!host_ok(val) || !copy_to(c->host, sizeof c->host, val)) {
            return "host: name or IPv4";
        }
    } else if (!strcmp(key, "rotation")) {
        if (!parse_int(val, 0, 180, &v) || (v != 0 && v != 180)) {
            return "rotation: 0 or 180";
        }
        c->rotation = v;
    } else if (!strcmp(key, "fg")) {
        if (!parse_colour(val, &c->fg)) {
            return "fg: #rrggbb";
        }
    } else if (!strcmp(key, "bg")) {
        if (!parse_colour(val, &c->bg)) {
            return "bg: #rrggbb";
        }
    } else if (!strcmp(key, "brightness")) {
        if (!parse_int(val, 1, 100, &c->brightness)) {
            return "brightness: 1..100";
        }
    } else if (!strcmp(key, "dim_after")) {
        if (!parse_int(val, 0, 86400, &c->dim_after_s)) {
            return "dim_after: seconds";
        }
    } else if (!strcmp(key, "ap_after")) {
        if (!parse_int(val, 0, 86400, &c->ap_after_s)) {
            return "ap_after: seconds";
        }
    } else if (!strcmp(key, "dim_brightness")) {
        if (!parse_int(val, 0, 100, &c->dim_brightness)) {
            return "dim_brightness 0..100";
        }
    } else if (!strcmp(key, "host_key")) {
        if (!md_hostkey_parse(val, strlen(val), &c->host_key)) {
            return "host_key: ecdsa key";
        }
    } else {
        return "unknown key";
    }
    return NULL;
}

int md_cfg_parse(struct md_cfg *c, const char *text, size_t len, char *err, size_t err_len)
{
    char line[256]; /* a host_key line is about 170 */
    int lineno = 0;
    size_t i = 0;
    set_err(err, err_len, "");
    /* A UTF-8 byte order mark from a Windows editor. */
    if (len >= 3 && (unsigned char)text[0] == 0xef && (unsigned char)text[1] == 0xbb &&
        (unsigned char)text[2] == 0xbf) {
        i = 3;
    }
    while (i < len) {
        size_t n = 0;
        int too_long = 0;
        lineno++;
        while (i < len && text[i] != '\n') {
            if (text[i] != '\r') {
                if (n + 1 < sizeof line) {
                    line[n++] = text[i];
                } else {
                    too_long = 1;
                }
            }
            i++;
        }
        i++; /* the '\n' */
        line[n] = '\0';
        if (too_long) {
            set_err(err, err_len, "line too long");
            return lineno;
        }
        char *key, *val;
        const char *why = NULL;
        int r = split(line, &key, &val, &why);
        if (r < 0) {
            set_err(err, err_len, why);
            return lineno;
        }
        if (r == 0) {
            continue;
        }
        why = apply(c, key, val);
        if (why) {
            set_err(err, err_len, why);
            return lineno;
        }
    }
    if (!c->ssid[0]) {
        set_err(err, err_len, "no ssid set");
        return MD_CFG_ERR_NO_SSID;
    }
    return 0;
}
