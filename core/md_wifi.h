/*
 * The receiver's own access point (docs/CONCEPT.md, "Away from home"): its
 * name and the one-time password kept on the card. No I/O; tested on the PC.
 */
#ifndef MD_WIFI_H
#define MD_WIFI_H

#include <stddef.h>
#include <stdint.h>

#define MD_WIFI_AP_SSID "move-disp"
#define MD_WIFI_AP_PASS_FILE "move-display.ap"
#define MD_WIFI_AP_PASS_LEN 16 /* [a-z]: about 75 bits, and easy to type on the Move */

/*
 * Makes a password from random bytes: each byte below 234 (= 9 x 26) is one
 * character, the rest are skipped, so every letter is equally likely.
 * out gets MD_WIFI_AP_PASS_LEN characters and a NUL. Returns 1, or 0 if the
 * bytes ran out first (give more).
 */
int md_wifi_pass_from_random(const uint8_t *rnd, size_t n, char out[MD_WIFI_AP_PASS_LEN + 1]);

#define MD_WIFI_PASS_MAX 63 /* WPA2 passphrase: 8..63 printable characters */

/* Reads the password file: its first line, without surrounding whitespace.
 * The format above is only how a new one is made; any WPA2 passphrase in
 * the file is used as it is. Returns 1 if usable. */
int md_wifi_pass_parse(const char *text, size_t len, char out[MD_WIFI_PASS_MAX + 1]);

#endif
