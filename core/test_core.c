/* PC tests for core/: config parser, receiver rules, renderer, text. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md_cfg.h"
#include "md_receiver.h"
#include "md_render.h"
#include "md_text.h"

static int failures, checks;

#define CHECK(cond)                                                       \
    do {                                                                  \
        checks++;                                                         \
        if (!(cond)) {                                                    \
            failures++;                                                   \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (0)

static int parse(struct md_cfg *c, const char *text, char *err)
{
    md_cfg_defaults(c);
    return md_cfg_parse(c, text, strlen(text), err, 32);
}

static void test_cfg(void)
{
    struct md_cfg c;
    char err[32];

    CHECK(parse(&c, "ssid = home\n", err) == 0);
    CHECK(!strcmp(c.ssid, "home") && !strcmp(c.pass, "") && !strcmp(c.host, "move.local"));
    CHECK(c.rotation == 0 && c.fg == 0xffffff && c.bg == 0 && c.brightness == 80);
    CHECK(c.dim_after_s == 60 && c.dim_brightness == 10);

    const char *full = "\xef\xbb\xbf# comment\r\n"
                       "  ssid = \"My Net # 2 \"  # trailing\r\n"
                       "pass=secret12\n"
                       "\n"
                       "host = 192.168.1.20\n"
                       "rotation = 180\n"
                       "fg = #FFa500\n"
                       "bg = 102030\n"
                       "brightness = 100\n"
                       "dim_after = 0\n"
                       "dim_brightness = 0"; /* no final newline */
    CHECK(parse(&c, full, err) == 0);
    CHECK(!strcmp(c.ssid, "My Net # 2 "));
    CHECK(!strcmp(c.pass, "secret12"));
    CHECK(!strcmp(c.host, "192.168.1.20"));
    CHECK(c.rotation == 180 && c.fg == 0xffa500 && c.bg == 0x102030);
    CHECK(c.brightness == 100 && c.dim_after_s == 0 && c.dim_brightness == 0);

    /* Unquoted: '#' after whitespace starts a comment; a leading '#' does not. */
    CHECK(parse(&c, "ssid = a#b   # note\nfg = #00ff00 # green\n", err) == 0);
    CHECK(!strcmp(c.ssid, "a#b") && c.fg == 0x00ff00);

    CHECK(parse(&c, "", err) == MD_CFG_ERR_NO_SSID && !strcmp(err, "no ssid set"));
    CHECK(parse(&c, "ssid = a\nsid = b\n", err) == 2 && !strcmp(err, "unknown key"));
    CHECK(parse(&c, "ssid = a\nrotation = 90\n", err) == 2);
    CHECK(parse(&c, "ssid = a\npass = short\n", err) == 2);
    CHECK(parse(&c, "ssid = a\npass = \"\"\n", err) == 0);
    CHECK(parse(&c, "ssid = a\nfg = #12345\n", err) == 2);
    CHECK(parse(&c, "ssid = a\nbrightness = 0\n", err) == 2);
    CHECK(parse(&c, "ssid = a\nbrightness = 50x\n", err) == 2);
    CHECK(parse(&c, "ssid = a\nhost = move local\n", err) == 2);
    CHECK(parse(&c, "ssid = \"open\n", err) == 1 && !strcmp(err, "missing closing quote"));
    CHECK(parse(&c, "just words\n", err) == 1);
    CHECK(parse(&c, "ssid = 123456789012345678901234567890123\n", err) == 1); /* 33 bytes */
    CHECK(parse(&c, "ssid = 12345678901234567890123456789012\n", err) == 0);  /* 32 bytes */
    /* 64 hex digits is a raw PSK; 64 non-hex is not. */
    char line[128];
    snprintf(line, sizeof line, "ssid=a\npass=%s\n", "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    CHECK(parse(&c, line, err) == 0);
    snprintf(line, sizeof line, "ssid=a\npass=%s\n", "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdeg");
    CHECK(parse(&c, line, err) == 2);
    /* Too long a line. */
    char big[300];
    memset(big, 'x', sizeof big);
    memcpy(big, "ssid=", 5);
    big[sizeof big - 1] = '\0';
    CHECK(parse(&c, big, err) == 1 && !strcmp(err, "line too long"));
}

static size_t frame(uint8_t *b, uint32_t session, uint32_t seq, uint8_t flags, uint8_t fill)
{
    struct md_head h = {.flags = flags, .session = session, .seq = seq, .t_us = seq * 10};
    uint8_t px[MD_FRAME_BYTES];
    memset(px, fill, sizeof px);
    return md_encode_frame(b, &h, px);
}

static size_t status(uint8_t *b, uint32_t code)
{
    struct md_head h = {0};
    return md_encode_status(b, &h, code);
}

static void test_receiver(void)
{
    struct md_receiver r;
    uint8_t b[MD_FRAME_LEN], hello[MD_HELLO_MAX_LEN];
    struct md_head h;
    size_t n;

    /* HELLO pacing and WANT_FRAME_NOW. */
    md_receiver_init(&r, 77);
    n = md_receiver_poll_hello(&r, 0, "t", hello);
    CHECK(n == MD_HEADER_LEN + 1 && md_decode_header(hello, n, &h));
    CHECK(h.type == MD_TYPE_HELLO && h.flags == MD_HELLO_WANT_FRAME_NOW);
    CHECK(h.session == 77 && h.seq == 0 && h.t_us == 0 && hello[MD_HEADER_LEN] == 't');
    CHECK(md_receiver_poll_hello(&r, 999, "t", hello) == 0);
    CHECK(md_receiver_hello_due_in(&r, 500) == 500);
    md_receiver_on_datagram(&r, b, frame(b, 1, 5, 0, 0xaa), 100);
    n = md_receiver_poll_hello(&r, 1000, "t", hello);
    CHECK(n && md_decode_header(hello, n, &h) && h.flags == 0 && h.seq == 5 && h.t_us == 50);

    /* Acceptance by session and seq. */
    md_receiver_init(&r, 1);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 10, 0, 1), 0) == MD_EV_DRAW);
    CHECK(!r.no_signal);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 10, 0, 2), 1) == MD_EV_NONE); /* duplicate */
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 9, 0, 2), 1) == MD_EV_NONE);  /* older */
    CHECK(r.frame[0] == 1);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 11, 0, 3), 2) == MD_EV_DRAW);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 2, 1, 0, 4), 3) == MD_EV_DRAW); /* daemon restart */
    CHECK(r.frame[0] == 4);
    md_receiver_init(&r, 1);
    md_receiver_on_datagram(&r, b, frame(b, 3, 0xffffffffu, 0, 0), 0);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 3, 0, 0, 5), 1) == MD_EV_DRAW); /* wrap */

    /* Refresh of the shown frame skips the panel. */
    md_receiver_init(&r, 1);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 1, 0, 7), 0) == MD_EV_DRAW);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 2, MD_FRAME_REFRESH, 7), 1000) == MD_EV_NONE);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 3, MD_FRAME_REFRESH, 8), 2000) == MD_EV_DRAW);
    md_receiver_panel_overwritten(&r);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 4, MD_FRAME_REFRESH, 8), 3000) == MD_EV_DRAW);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 5, MD_FRAME_SOURCE_STALE | MD_FRAME_REFRESH, 8),
                                  4000) == MD_EV_NONE);
    CHECK(r.stale);

    /* No signal after 3 s and on STOPPING. */
    md_receiver_init(&r, 1);
    CHECK(r.no_signal);
    md_receiver_on_datagram(&r, b, frame(b, 1, 1, 0, 1), 1000);
    CHECK(!md_receiver_poll_timeout(&r, 4000));
    CHECK(md_receiver_poll_timeout(&r, 4001));
    CHECK(r.no_signal);
    CHECK(!md_receiver_poll_timeout(&r, 5000)); /* reported once */
    n = md_receiver_poll_hello(&r, 10000, "t", hello);
    CHECK(n && md_decode_header(hello, n, &h) && h.flags == MD_HELLO_WANT_FRAME_NOW);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 2, MD_FRAME_REFRESH, 1), 11000) == MD_EV_DRAW);
    CHECK(md_receiver_on_datagram(&r, b, status(b, MD_STATUS_STOPPING), 11001) == MD_EV_STOPPED);
    CHECK(r.no_signal);
    CHECK(md_receiver_on_datagram(&r, b, status(b, MD_STATUS_NO_SOURCE), 11002) == MD_EV_NO_SOURCE);

    /* Restart: hello at once, with WANT_FRAME_NOW; old frames still dropped. */
    md_receiver_init(&r, 1);
    md_receiver_on_datagram(&r, b, frame(b, 1, 10, 0, 1), 0);
    md_receiver_poll_hello(&r, 0, "", hello);
    md_receiver_restart(&r);
    n = md_receiver_poll_hello(&r, 10, "", hello);
    CHECK(n && md_decode_header(hello, n, &h) && h.flags == MD_HELLO_WANT_FRAME_NOW);
    CHECK(md_receiver_on_datagram(&r, b, frame(b, 1, 9, 0, 1), 20) == MD_EV_NONE);

    /* Garbage and HELLOs are ignored. */
    md_receiver_init(&r, 1);
    CHECK(md_receiver_on_datagram(&r, (const uint8_t *)"nope", 4, 0) == MD_EV_NONE);
    struct md_head hh = {.session = 1, .seq = 1, .t_us = 1};
    n = md_encode_hello(hello, &hh, "");
    CHECK(md_receiver_on_datagram(&r, hello, n, 0) == MD_EV_NONE);
    n = frame(b, 1, 1, 0, 0);
    CHECK(md_receiver_on_datagram(&r, b, n - 1, 0) == MD_EV_NONE); /* short */
}

static uint16_t *panel_buf(void)
{
    static uint16_t *p;
    if (!p) {
        p = malloc((size_t)MD_PANEL_W * MD_PANEL_H * sizeof *p);
    }
    return p;
}

static long count(const uint16_t *p, uint16_t v)
{
    long n = 0;
    for (long i = 0; i < (long)MD_PANEL_W * MD_PANEL_H; i++) {
        n += p[i] == v;
    }
    return n;
}

static void test_render(void)
{
    uint8_t px[MD_FRAME_BYTES] = {0};
    uint16_t row[MD_PANEL_W];
    uint16_t *p = panel_buf();
    const uint16_t fg = 0xffff, bg = 0x0841;

    CHECK(md_rgb565(0xffffff) == 0xffff && md_rgb565(0) == 0);
    CHECK(md_rgb565(0xff0000) == 0xf800 && md_rgb565(0x00ff00) == 0x07e0 && md_rgb565(0x0000ff) == 0x001f);

    /* Source (0,0) and (127,63) lit. */
    px[0] = 0x01;
    px[7 * 128 + 127] = 0x80;

    md_render(px, p, 0, fg, bg, row);
    CHECK(count(p, fg) == 2 * MD_SCALE * MD_SCALE);
    /* rotation 0: view (vx, vy) -> panel (719 - vy, vx). Source (0,0) is
     * view x 0..9, y 40..49 -> panel rows 0..9, columns 670..679. */
    CHECK(p[0 * MD_PANEL_W + 679] == fg && p[9 * MD_PANEL_W + 670] == fg);
    CHECK(p[0 * MD_PANEL_W + 680] == bg && p[0 * MD_PANEL_W + 669] == bg && p[10 * MD_PANEL_W + 679] == bg);
    /* Source (127,63): view x 1270..1279, y 670..679 -> rows 1270..1279, columns 40..49. */
    CHECK(p[1279 * MD_PANEL_W + 40] == fg && p[1270 * MD_PANEL_W + 49] == fg);
    /* Bars: panel columns 0..39 and 680..719 are background everywhere. */
    int bars_ok = 1;
    for (int y = 0; y < MD_PANEL_H; y++) {
        for (int x = 0; x < 40; x++) {
            bars_ok &= p[y * MD_PANEL_W + x] == bg && p[y * MD_PANEL_W + 719 - x] == bg;
        }
    }
    CHECK(bars_ok);

    md_render(px, p, 180, fg, bg, row);
    CHECK(count(p, fg) == 2 * MD_SCALE * MD_SCALE);
    /* rotation 180: view (vx, vy) -> panel (vy, 1279 - vx). Source (0,0) ->
     * rows 1270..1279, columns 40..49. */
    CHECK(p[1279 * MD_PANEL_W + 40] == fg && p[1270 * MD_PANEL_W + 49] == fg);
    CHECK(p[0 * MD_PANEL_W + 670] == fg && p[9 * MD_PANEL_W + 679] == fg);

    /* All lit: exactly the 1280x640 image area is foreground. */
    memset(px, 0xff, sizeof px);
    md_render(px, p, 0, fg, bg, row);
    CHECK(count(p, fg) == 1280L * 640L);
}

static void test_text(void)
{
    uint8_t f[MD_FRAME_BYTES];
    const char *one[] = {"no signal"};
    md_text_status(f, one, 1);
    int minx = 999, maxx = -1, miny = 999, maxy = -1, lit = 0;
    for (int y = 0; y < MD_SRC_H; y++) {
        for (int x = 0; x < MD_SRC_W; x++) {
            if (md_src_pixel(f, x, y)) {
                lit++;
                minx = x < minx ? x : minx;
                maxx = x > maxx ? x : maxx;
                miny = y < miny ? y : miny;
                maxy = y > maxy ? y : maxy;
            }
        }
    }
    CHECK(lit > 0);
    CHECK(abs(minx - (127 - maxx)) <= 6);   /* roughly centred */
    CHECK(miny >= 24 && maxy < 40);         /* one line in the middle */

    /* Long lines are clipped to 21 characters, more than 5 lines dropped. */
    const char *many[] = {"0123456789012345678901234", "b", "c", "d", "e", "f"};
    md_text_status(f, many, 6);
    int rightmost = -1;
    for (int y = 0; y < 12; y++) {
        for (int x = 0; x < MD_SRC_W; x++) {
            if (md_src_pixel(f, x, y + 2)) {
                rightmost = x > rightmost ? x : rightmost;
            }
        }
    }
    CHECK(rightmost < 1 + 21 * 6 + 1);
    const char *nul[] = {NULL, "x"};
    md_text_status(f, nul, 2); /* NULL is a blank line, no crash */
    CHECK(1);
}

/* The shipped example must parse (path given by the Makefile). */
static void test_example(const char *path)
{
    static char text[MD_CFG_MAX_BYTES];
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    size_t n = fread(text, 1, sizeof text, f);
    fclose(f);
    struct md_cfg c;
    char err[32];
    md_cfg_defaults(&c);
    int line = md_cfg_parse(&c, text, n, err, sizeof err);
    if (line) {
        fprintf(stderr, "%s: line %d: %s\n", path, line, err);
    }
    CHECK(line == 0 && !strcmp(c.ssid, "My Network") && !strcmp(c.host, "move.local"));
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        test_example(argv[1]);
    }
    test_cfg();
    test_receiver();
    test_render();
    test_text();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
