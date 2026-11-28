#include "md_wifi.h"

static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz";

int md_wifi_pass_from_random(const uint8_t *rnd, size_t n, char out[MD_WIFI_AP_PASS_LEN + 1])
{
    size_t k = 0;
    for (size_t i = 0; i < n && k < MD_WIFI_AP_PASS_LEN; i++) {
        if (rnd[i] < 234) {
            out[k++] = alphabet[rnd[i] % 26];
        }
    }
    out[k] = '\0';
    return k == MD_WIFI_AP_PASS_LEN;
}

int md_wifi_pass_parse(const char *text, size_t len, char out[MD_WIFI_PASS_MAX + 1])
{
    size_t a = 0, b;
    while (a < len && (text[a] == ' ' || text[a] == '\t')) {
        a++;
    }
    b = a;
    while (b < len && text[b] != '\n' && text[b] != '\r') {
        b++;
    }
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t')) {
        b--;
    }
    size_t n = b - a;
    if (n < 8 || n > MD_WIFI_PASS_MAX) {
        return 0;
    }
    for (size_t i = 0; i < n; i++) {
        if (text[a + i] < 0x20 || text[a + i] > 0x7e) {
            return 0;
        }
        out[i] = text[a + i];
    }
    out[n] = '\0';
    return 1;
}
