/* PC tests for core/: config parser, receiver rules, renderer, text, ssh
 * formats and the ssh start rules. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md_cfg.h"
#include "md_gesture.h"
#include "md_light.h"
#include "md_receiver.h"
#include "md_render.h"
#include "md_ssh.h"
#include "md_sshstart.h"
#include "md_text.h"
#include "md_wifi.h"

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
    CHECK(c.rotation == 180 && c.fg == 0xffffff && c.bg == 0 && c.brightness == 80);
    CHECK(c.dim_after_s == 60 && c.dim_brightness == 10);

    const char *full = "\xef\xbb\xbf# comment\r\n"
                       "  ssid = \"My Net # 2 \"  # trailing\r\n"
                       "pass=secret12\n"
                       "\n"
                       "host = 192.168.1.20\n"
                       "rotation = 0\n"
                       "fg = #FFa500\n"
                       "bg = 102030\n"
                       "brightness = 100\n"
                       "dim_after = 0\n"
                       "dim_brightness = 0"; /* no final newline */
    CHECK(parse(&c, full, err) == 0);
    CHECK(!strcmp(c.ssid, "My Net # 2 "));
    CHECK(!strcmp(c.pass, "secret12"));
    CHECK(!strcmp(c.host, "192.168.1.20"));
    CHECK(c.rotation == 0 && c.fg == 0xffa500 && c.bg == 0x102030);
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

/* A key from `ssh-keygen -t ecdsa -b 256`: its point, and the line it wrote. */
static const uint8_t test_q[MD_SSH_P256_POINT] = {
    0x04, 0xe1, 0x37, 0x5d, 0xc8, 0xd1, 0x4c, 0xec, 0x83, 0x92, 0x52, 0xbc, 0x16, 0x12, 0x9a, 0x5b, 0x62,
    0xe3, 0x9a, 0x11, 0xe5, 0xac, 0xe0, 0x78, 0x77, 0xc5, 0xb7, 0x58, 0xdc, 0xae, 0x08, 0xfe, 0xb8, 0x62,
    0x2f, 0x8e, 0x54, 0x23, 0x69, 0xd7, 0xc0, 0x8c, 0x6c, 0x68, 0x89, 0xa1, 0x8c, 0x80, 0xb3, 0x70, 0xa1,
    0x07, 0xa8, 0x78, 0xcd, 0xce, 0x7c, 0xa1, 0x8c, 0x94, 0x8d, 0x3b, 0x87, 0xbe, 0xce};
#define TEST_B64 "AAAAE2VjZHNhLXNoYTItbmlzdHAyNTYAAAAIbmlzdHAyNTYAAABBBOE3XcjRTOyDklK8FhKaW2LjmhHlrOB4d8W3WNyuCP64Yi+OVCNp18CMbGiJoYyAs3ChB6h4zc58oYyUjTuHvs4="

static void test_ssh_formats(void)
{
    char out[MD_SSH_LINE_MAX];
    uint8_t buf[64];

    /* RFC 4648 test vectors. */
    const char *plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    const char *enc[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (int i = 0; i < 7; i++) {
        size_t n = strlen(plain[i]);
        CHECK(md_b64_encode((const uint8_t *)plain[i], n, out, sizeof out) == strlen(enc[i]));
        CHECK(!strcmp(out, enc[i]));
        CHECK(md_b64_decode(enc[i], strlen(enc[i]), buf, sizeof buf) == (int)n);
        CHECK(!memcmp(buf, plain[i], n));
    }
    CHECK(md_b64_encode((const uint8_t *)"foo", 3, out, 4) == 0); /* no room for the NUL */
    CHECK(md_b64_decode("Zm9", 3, buf, sizeof buf) == -1);
    CHECK(md_b64_decode("Zm=v", 4, buf, sizeof buf) == -1);
    CHECK(md_b64_decode("Zg==Zg==", 8, buf, sizeof buf) == -1);
    CHECK(md_b64_decode("Zm9*", 4, buf, sizeof buf) == -1);
    CHECK(md_b64_decode("Zm9vYmFy", 8, buf, 5) == -1);

    /* Our public key line is byte for byte what ssh-keygen writes. */
    size_t n = md_ssh_pub_line(test_q, "move-display-tab5", out, sizeof out);
    CHECK(n == strlen(out) && !strcmp(out, "ecdsa-sha2-nistp256 " TEST_B64 " move-display-tab5\n"));
    CHECK(md_ssh_pub_line(test_q, "move-display-tab5", out, 100) == 0);

    /* Host keys: ssh-keyscan output, the bare form, comments, junk. */
    struct md_hostkey a, b;
    const char *scan = "# move.local:22 SSH-2.0-OpenSSH_8.9\n"
                       "move.local ecdsa-sha2-nistp256 " TEST_B64 "\n";
    CHECK(md_hostkey_parse(scan, strlen(scan), &a) == 1 && a.len == 104);
    CHECK(!memcmp(a.blob + 39, test_q, sizeof test_q));
    const char *bare = "  ecdsa-sha2-nistp256 " TEST_B64 " some comment\r\n";
    CHECK(md_hostkey_parse(bare, strlen(bare), &b) == 1 && md_hostkey_equal(&a, &b));
    CHECK(md_hostkey_format(&a, out, sizeof out) > 0 && !strcmp(out, "ecdsa-sha2-nistp256 " TEST_B64 "\n"));
    CHECK(md_hostkey_parse(out, strlen(out), &b) == 1 && md_hostkey_equal(&a, &b));
    b.blob[50] ^= 1;
    CHECK(!md_hostkey_equal(&a, &b));
    const char *ed = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIJdD7y3aLq454yWBdwLWbieU1ebz9/cu7/QEXn9OIeZJ\n";
    CHECK(md_hostkey_parse(ed, strlen(ed), &b) == 0);
    /* Right type word, but the blob is an ed25519 key. */
    const char *lie = "ecdsa-sha2-nistp256 AAAAC3NzaC1lZDI1NTE5AAAAIJdD7y3aLq454yWBdwLWbieU1ebz9/cu7/QEXn9OIeZJ\n";
    CHECK(md_hostkey_parse(lie, strlen(lie), &b) == 0 && b.len == 0);
    CHECK(md_hostkey_parse("", 0, &b) == 0 && md_hostkey_parse("# x\n\n", 5, &b) == 0);
    struct md_hostkey none = {0};
    CHECK(!md_hostkey_equal(&none, &none));

    /* The setting, pasted from ssh-keyscan with the host name in front. */
    struct md_cfg c;
    char err[32];
    CHECK(parse(&c, "ssid = a\nhost_key = move.local ecdsa-sha2-nistp256 " TEST_B64 "\n", err) == 0);
    CHECK(md_hostkey_equal(&c.host_key, &a));
    CHECK(parse(&c, "ssid = a\n", err) == 0 && c.host_key.len == 0);
    CHECK(parse(&c, "ssid = a\nhost_key = ssh-rsa AAAA\n", err) == 2 && !strcmp(err, "host_key: ecdsa key"));
}

static void test_sshstart(void)
{
    struct md_sshstart s;
    const char *l[2];

    md_ss_init(&s, 0, 0);
    CHECK(md_ss_poll(&s, 100000) == 0); /* no key: never */

    md_ss_init(&s, 1, 1000);
    md_ss_link_up(&s, 5000);
    CHECK(md_ss_text(&s, l) == 0);
    CHECK(md_ss_poll(&s, 7999) == 0);
    CHECK(md_ss_poll(&s, 8000) == 1); /* 3 s of HELLOs without an answer */
    CHECK(s.busy && md_ss_poll(&s, 8001) == 0);
    CHECK(md_ss_text(&s, l) == 2 && !strcmp(l[0], "ssh port 22:") && !strcmp(l[1], "connecting"));

    /* Started, but no picture: 10 s, 30 s, then every 60 s. */
    md_ss_done(&s, MD_SS_STARTED, 9000);
    CHECK(md_ss_text(&s, l) == 1 && !strcmp(l[0], "ssh: daemon started"));
    CHECK(md_ss_poll(&s, 18999) == 0 && md_ss_poll(&s, 19000) == 1);
    md_ss_done(&s, MD_SS_REFUSED, 20000);
    CHECK(md_ss_text(&s, l) == 2 && !strcmp(l[1], "connection refused"));
    CHECK(md_ss_poll(&s, 49999) == 0 && md_ss_poll(&s, 50000) == 1);
    md_ss_done(&s, MD_SS_AUTH, 50000);
    CHECK(md_ss_text(&s, l) == 2 && !strcmp(l[0], "ssh: publickey denied"));
    CHECK(md_ss_poll(&s, 109999) == 0 && md_ss_poll(&s, 110000) == 1);
    md_ss_done(&s, MD_SS_AUTH, 110000);
    CHECK(md_ss_poll(&s, 169999) == 0 && md_ss_poll(&s, 170000) == 1);
    md_ss_done(&s, MD_SS_RUNNING, 170000);

    /* A frame (or NO_SOURCE, or STOPPING) clears it all. */
    md_ss_heard(&s, 171000);
    CHECK(md_ss_text(&s, l) == 0 && s.fails == 0);
    CHECK(md_ss_poll(&s, 173999) == 0 && md_ss_poll(&s, 174000) == 1);

    /* Stopped in the tool: every 60 s, and it says so. */
    md_ss_done(&s, MD_SS_STOPPED, 175000);
    CHECK(md_ss_text(&s, l) == 2 && !strcmp(l[0], "ssh: daemon stopped"));
    CHECK(md_ss_poll(&s, 234999) == 0 && md_ss_poll(&s, 235000) == 1);

    /* Host key changed: never again, not even after a frame. */
    md_ss_done(&s, MD_SS_HOSTKEY_CHANGED, 236000);
    CHECK(md_ss_text(&s, l) == 2 && !strcmp(l[0], "ssh: host key changed"));
    CHECK(md_ss_poll(&s, 10000000) == 0);
    md_ss_heard(&s, 10000001);
    CHECK(md_ss_poll(&s, 20000000) == 0);

    /* Every status line fits the screen. */
    for (int r = MD_SS_STARTED; r <= MD_SS_ERROR; r++) {
        md_ss_init(&s, 1, 0);
        md_ss_done(&s, (enum md_ss_result)r, 0);
        int n = md_ss_text(&s, l);
        CHECK(n >= 1 && n <= 2);
        for (int i = 0; i < n; i++) {
            CHECK(strlen(l[i]) <= MD_TEXT_LINE_CHARS);
        }
        CHECK(strcmp(md_ss_result_name((enum md_ss_result)r), "?") != 0);
    }

    CHECK(md_ss_logged_in(MD_SS_STOPPED) && md_ss_logged_in(MD_SS_DAEMON_FAILED));
    CHECK(!md_ss_logged_in(MD_SS_AUTH) && !md_ss_logged_in(MD_SS_REFUSED) && !md_ss_logged_in(MD_SS_ERROR));
    CHECK(md_ss_parse_word("started\n", 0) == MD_SS_STARTED);
    CHECK(md_ss_parse_word("running", 0) == MD_SS_RUNNING);
    CHECK(md_ss_parse_word("stopped\r\n", 0) == MD_SS_STOPPED);
    CHECK(md_ss_parse_word("failed\n", 1) == MD_SS_DAEMON_FAILED);
    CHECK(md_ss_parse_word("started\n", 1) == MD_SS_ERROR);
    CHECK(md_ss_parse_word("", 0) == MD_SS_ERROR);
    CHECK(md_ss_parse_word("startedx", 0) == MD_SS_ERROR);
}

/* The touch mapping is md_render's, inverted: light one source pixel, find
 * it on the panel, map that panel point back, land in the same source pixel. */
static void test_touch_mapping(void)
{
    uint16_t row[MD_PANEL_W];
    uint16_t *p = panel_buf();
    const int pts[][2] = {{0, 0}, {127, 63}, {5, 60}, {100, 3}};
    for (int rot = 0; rot <= 180; rot += 180) {
        for (size_t k = 0; k < sizeof pts / sizeof pts[0]; k++) {
            uint8_t px[MD_FRAME_BYTES] = {0};
            int sx = pts[k][0], sy = pts[k][1];
            px[(sy >> 3) * MD_SRC_W + sx] = (uint8_t)(1u << (sy & 7));
            md_render(px, p, rot, 0xffff, 0, row);
            int found = 0, ok = 1;
            for (int y = 0; y < MD_PANEL_H; y++) {
                for (int x = 0; x < MD_PANEL_W; x++) {
                    if (p[y * MD_PANEL_W + x] != 0xffff) {
                        continue;
                    }
                    found++;
                    int vx, vy;
                    md_render_view_from_panel(x, y, rot, &vx, &vy);
                    int top = (MD_VIEW_H - MD_SRC_H * MD_SCALE) / 2;
                    ok &= vx / MD_SCALE == sx && (vy - top) / MD_SCALE == sy && vy >= top;
                }
            }
            CHECK(found == MD_SCALE * MD_SCALE && ok);
        }
    }
}

static void test_gesture(void)
{
    struct md_gesture g;
    int level = 0;
    md_gesture_init(&g, -1.0f);

    /* Normalised: y up. Swipe up by 0.75 (half the full scale) from 50:
     * 100; then down to 26. */
    CHECK(md_gesture_update(&g, 1, 0.0f, -0.2f, 0, 50, &level) == MD_G_TOUCH);
    CHECK(md_gesture_update(&g, 1, 0.0f, -0.17f, 10, 50, &level) == MD_G_NONE); /* within the slop */
    CHECK(md_gesture_update(&g, 1, 0.01f, -0.1f, 20, 50, &level) == MD_G_NONE); /* recognised, starts here */
    CHECK(md_gesture_update(&g, 1, 0.01f, 0.2f, 40, 50, &level) == MD_G_LEVEL && level == 70);
    CHECK(md_gesture_update(&g, 1, 0.01f, 0.65f, 60, 50, &level) == MD_G_LEVEL && level == 100);
    CHECK(md_gesture_update(&g, 1, 0.01f, 0.9f, 70, 50, &level) == MD_G_NONE); /* still 100: no event */
    CHECK(md_gesture_update(&g, 1, 0.01f, -0.46f, 80, 50, &level) == MD_G_LEVEL && level == 26);
    CHECK(md_gesture_update(&g, 0, 0, 0, 90, 50, &level) == MD_G_NONE); /* a swipe is no tap */

    md_gesture_init(&g, -1.0f);
    md_gesture_update(&g, 1, 0.0f, 0.8f, 0, 20, &level);
    md_gesture_update(&g, 1, 0.0f, 0.7f, 10, 20, &level);
    CHECK(md_gesture_update(&g, 1, 0.0f, -0.9f, 20, 20, &level) == MD_G_LEVEL && level == MD_G_MIN_LEVEL);

    /* Sideways: nothing. */
    md_gesture_init(&g, -1.0f);
    md_gesture_update(&g, 1, -0.8f, 0.0f, 0, 50, &level);
    CHECK(md_gesture_update(&g, 1, -0.6f, 0.02f, 10, 50, &level) == MD_G_NONE);
    CHECK(md_gesture_update(&g, 1, 0.5f, 0.6f, 20, 50, &level) == MD_G_NONE);
    md_gesture_update(&g, 0, 0, 0, 30, 50, &level);

    /* Double tap, with where it was; a single tap once the window passed;
     * a slow pair is two single taps. */
    md_gesture_init(&g, -1.0f);
    CHECK(md_gesture_update(&g, 1, -0.5f, 0.3f, 1000, 50, &level) == MD_G_TOUCH);
    CHECK(md_gesture_update(&g, 0, 0, 0, 1080, 50, &level) == MD_G_NONE);
    CHECK(md_gesture_update(&g, 1, -0.49f, 0.3f, 1250, 50, &level) == MD_G_TOUCH);
    CHECK(md_gesture_update(&g, 0, 0, 0, 1320, 50, &level) == MD_G_DOUBLE_TAP && g.tap_x == -0.5f && g.tap_y == 0.3f);
    CHECK(md_gesture_update(&g, 0, 0, 0, 2000, 50, &level) == MD_G_NONE); /* nothing pending */
    CHECK(md_gesture_update(&g, 1, 0.2f, -0.4f, 2000, 50, &level) == MD_G_TOUCH);
    CHECK(md_gesture_update(&g, 0, 0, 0, 2050, 50, &level) == MD_G_NONE);
    CHECK(md_gesture_update(&g, 0, 0, 0, 2440, 50, &level) == MD_G_NONE); /* still in the window */
    CHECK(md_gesture_update(&g, 0, 0, 0, 2460, 50, &level) == MD_G_TAP && g.tap_x == 0.2f && g.tap_y == -0.4f);
    CHECK(md_gesture_update(&g, 0, 0, 0, 2480, 50, &level) == MD_G_NONE); /* once */
    /* A tap, then the next touch only after the window: the old tap comes
     * with that touch-down, and the new one is a tap of its own. */
    CHECK(md_gesture_update(&g, 1, 0.1f, 0.1f, 3000, 50, &level) == MD_G_TOUCH);
    md_gesture_update(&g, 0, 0, 0, 3050, 50, &level);
    CHECK(md_gesture_update(&g, 1, 0.6f, 0.6f, 3600, 50, &level) == MD_G_TAP && g.tap_x == 0.1f);
    CHECK(md_gesture_update(&g, 0, 0, 0, 3650, 50, &level) == MD_G_NONE);
    CHECK(md_gesture_update(&g, 0, 0, 0, 4100, 50, &level) == MD_G_TAP && g.tap_x == 0.6f);
    /* Swipes only from the right half when asked; the left half swipes nothing. */
    md_gesture_init(&g, 0.0f);
    md_gesture_update(&g, 1, -0.5f, 0.0f, 0, 50, &level);
    CHECK(md_gesture_update(&g, 1, -0.5f, 0.5f, 20, 50, &level) == MD_G_NONE);
    CHECK(md_gesture_update(&g, 1, -0.5f, 0.9f, 40, 50, &level) == MD_G_NONE);
    md_gesture_update(&g, 0, 0, 0, 60, 50, &level);
    md_gesture_update(&g, 1, 0.5f, 0.0f, 100, 50, &level);
    md_gesture_update(&g, 1, 0.5f, 0.1f, 120, 50, &level);
    CHECK(md_gesture_update(&g, 1, 0.5f, 0.85f, 140, 50, &level) == MD_G_LEVEL && level == 100);
    md_gesture_update(&g, 0, 0, 0, 160, 50, &level);

    /* A long press is no tap. */
    md_gesture_init(&g, -1.0f);
    md_gesture_update(&g, 1, 0.1f, 0.1f, 0, 50, &level);
    md_gesture_update(&g, 0, 0, 0, 50, 50, &level);
    md_gesture_update(&g, 1, 0.1f, 0.1f, 100, 50, &level);
    CHECK(md_gesture_update(&g, 0, 0, 0, 500, 50, &level) == MD_G_NONE);
}

static void test_wifi(void)
{
    char pw[MD_WIFI_AP_PASS_LEN + 1];
    uint8_t rnd[64];
    for (int i = 0; i < 64; i++) {
        rnd[i] = (uint8_t)(i * 37 + 11);
    }
    CHECK(md_wifi_pass_from_random(rnd, sizeof rnd, pw) == 1 && strlen(pw) == MD_WIFI_AP_PASS_LEN);
    int ok = 1;
    for (int i = 0; i < MD_WIFI_AP_PASS_LEN; i++) {
        ok &= pw[i] >= 'a' && pw[i] <= 'z';
    }
    CHECK(ok);
    /* Bytes 234..255 are skipped (no bias towards the first letters). */
    uint8_t skip[20] = {234, 240, 250, 255};
    for (int i = 4; i < 20; i++) {
        skip[i] = (uint8_t)(i - 4);
    }
    CHECK(md_wifi_pass_from_random(skip, sizeof skip, pw) == 1 && !strcmp(pw, "abcdefghijklmnop"));
    CHECK(md_wifi_pass_from_random(skip, 10, pw) == 0); /* ran out */
    /* Every value 0..233 maps evenly: 9 times each of the 26 letters. */
    int count[26] = {0};
    for (int v = 0; v < 234; v++) {
        uint8_t sixteen[16];
        char one[MD_WIFI_AP_PASS_LEN + 1];
        memset(sixteen, v, sizeof sixteen);
        md_wifi_pass_from_random(sixteen, 16, one);
        count[one[0] - 'a']++;
    }
    int even = 1;
    for (int i = 0; i < 26; i++) {
        even &= count[i] == 9;
    }
    CHECK(even);

    /* Reading takes any WPA2 passphrase: the first line, trimmed. */
    char rd[MD_WIFI_PASS_MAX + 1];
    CHECK(md_wifi_pass_parse("kqxbqzmeaozdwhel\n", 17, rd) == 1 && !strcmp(rd, "kqxbqzmeaozdwhel"));
    CHECK(md_wifi_pass_parse("k3x9q2m7a0z4w8e1", 16, rd) == 1); /* the first format, with digits */
    CHECK(md_wifi_pass_parse("  My Own Pass 1!\r\nmore\n", 24, rd) == 1 && !strcmp(rd, "My Own Pass 1!"));
    CHECK(md_wifi_pass_parse("short", 5, rd) == 0);        /* WPA2 needs 8 */
    CHECK(md_wifi_pass_parse("\n\n", 2, rd) == 0);
    char big[70];
    memset(big, 'a', sizeof big);
    CHECK(md_wifi_pass_parse(big, 63, rd) == 1 && md_wifi_pass_parse(big, 64, rd) == 0);
    CHECK(md_wifi_pass_parse("tab\there12", 11, rd) == 0); /* control characters */

    /* Menu taps: line of a 5-line status screen. */
    CHECK(md_text_line_at(5, 1) == -1 && md_text_line_at(5, 2) == 0 && md_text_line_at(5, 13) == 0);
    CHECK(md_text_line_at(5, 14) == 1 && md_text_line_at(5, 61) == 4 && md_text_line_at(5, 62) == -1);
    CHECK(md_text_line_at(3, 14) == 0 && md_text_line_at(3, 49) == 2 && md_text_line_at(3, 50) == -1);

    struct md_cfg c;
    char err[32];
    CHECK(parse(&c, "ssid = a\n", err) == 0 && c.ap_after_s == 20);
    CHECK(parse(&c, "ssid = a\nap_after = 0\n", err) == 0 && c.ap_after_s == 0);
    CHECK(parse(&c, "ssid = a\nap_after = x\n", err) == 2);
}

static void test_light(void)
{
    /* Exponential in the level: the same ratio per step. */
    CHECK(md_light_from_level(0) == 0.0f && md_light_from_level(100) == 1.0f);
    CHECK(md_light_from_level(1) > 0.00124f && md_light_from_level(1) < 0.00126f);
    int ratios_ok = 1;
    for (int l = 2; l <= 100; l++) {
        float r = md_light_from_level(l) / md_light_from_level(l - 1);
        ratios_ok &= r > 1.06f && r < 1.08f;
    }
    CHECK(ratios_ok);
    CHECK(md_light_from_level(50) < 0.05f); /* the upper half is a real change */

    /* A board's split, with the Tab5's backlight floor (0.5 %). */
    int bl, cp;
    md_light_split(1.0f, 50, &bl, &cp);
    CHECK(bl == 10000 && cp == 1000);
    md_light_split(0.0f, 50, &bl, &cp);
    CHECK(bl == 0);
    md_light_split(0.02f, 50, &bl, &cp);
    CHECK(bl == 200 && cp == 1000);
    md_light_split(md_light_from_level(1), 50, &bl, &cp);
    CHECK(bl == 50 && cp == 250);
    /* Backlight x colour is the light, everywhere (to rounding). */
    int product_ok = 1;
    for (int l = 1; l <= 100; l++) {
        float want = md_light_from_level(l);
        md_light_split(want, 50, &bl, &cp);
        float got = bl / 1e4f * cp / 1e3f;
        product_ok &= got > want * 0.97f && got < want * 1.03f;
        product_ok &= cp == 1000 || bl == 50;
    }
    CHECK(product_ok);

    CHECK(md_rgb_scale(0xffffff, 1000) == 0xffffff && md_rgb_scale(0xffffff, 0) == 0);
    CHECK(md_rgb_scale(0xff8000, 500) == 0x804000);
    CHECK(md_rgb_scale(0x102030, 80) == 0x010304); /* 1.28, 2.56, 3.84 rounded */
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
    test_ssh_formats();
    test_sshstart();
    test_touch_mapping();
    test_gesture();
    test_light();
    test_wifi();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
