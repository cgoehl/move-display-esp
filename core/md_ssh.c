#include "md_ssh.h"

#include <string.h>

static const char b64_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t md_b64_encode(const uint8_t *in, size_t n, char *out, size_t cap)
{
    size_t need = (n + 2) / 3 * 4;
    if (need + 1 > cap) {
        return 0;
    }
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n) {
            v |= (uint32_t)in[i + 1] << 8;
        }
        if (i + 2 < n) {
            v |= in[i + 2];
        }
        out[o++] = b64_chars[v >> 18 & 63];
        out[o++] = b64_chars[v >> 12 & 63];
        out[o++] = i + 1 < n ? b64_chars[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? b64_chars[v & 63] : '=';
    }
    out[o] = '\0';
    return o;
}

static int b64_value(char c)
{
    const char *p = c ? strchr(b64_chars, c) : NULL;
    return p ? (int)(p - b64_chars) : -1;
}

int md_b64_decode(const char *in, size_t n, uint8_t *out, size_t cap)
{
    if (n % 4) {
        return -1;
    }
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        int v[4];
        int pad = 0;
        for (int k = 0; k < 4; k++) {
            if (in[i + k] == '=' && i + 4 == n && k >= 2) {
                v[k] = 0;
                pad++;
            } else if (pad || (v[k] = b64_value(in[i + k])) < 0) {
                return -1; /* data after '=', or not base64 */
            }
        }
        uint32_t w = (uint32_t)v[0] << 18 | (uint32_t)v[1] << 12 | (uint32_t)v[2] << 6 | (uint32_t)v[3];
        for (int k = 0; k < 3 - pad; k++) {
            if (o >= cap) {
                return -1;
            }
            out[o++] = (uint8_t)(w >> (16 - 8 * k));
        }
    }
    return (int)o;
}

static size_t put_string(uint8_t *p, const void *s, size_t n)
{
    p[0] = (uint8_t)(n >> 24);
    p[1] = (uint8_t)(n >> 16);
    p[2] = (uint8_t)(n >> 8);
    p[3] = (uint8_t)n;
    memcpy(p + 4, s, n);
    return 4 + n;
}

size_t md_ssh_p256_blob(const uint8_t q[MD_SSH_P256_POINT], uint8_t *blob, size_t cap)
{
    size_t need = 4 + strlen(MD_SSH_KEY_TYPE) + 4 + 8 + 4 + MD_SSH_P256_POINT;
    if (cap < need) {
        return 0;
    }
    size_t n = put_string(blob, MD_SSH_KEY_TYPE, strlen(MD_SSH_KEY_TYPE));
    n += put_string(blob + n, "nistp256", 8);
    n += put_string(blob + n, q, MD_SSH_P256_POINT);
    return n;
}

size_t md_ssh_pub_line(const uint8_t q[MD_SSH_P256_POINT], const char *comment, char *out, size_t cap)
{
    uint8_t blob[MD_SSH_BLOB_MAX];
    char b64[MD_SSH_LINE_MAX];
    size_t bl = md_ssh_p256_blob(q, blob, sizeof blob);
    if (!bl || !md_b64_encode(blob, bl, b64, sizeof b64)) {
        return 0;
    }
    size_t need = strlen(MD_SSH_KEY_TYPE) + 1 + strlen(b64) + 1 + strlen(comment) + 1;
    if (need + 1 > cap) {
        return 0;
    }
    strcpy(out, MD_SSH_KEY_TYPE " ");
    strcat(out, b64);
    strcat(out, " ");
    strcat(out, comment);
    strcat(out, "\n");
    return need;
}

/* One whitespace-separated word of a line: [*p, end). */
static const char *word(const char **p, const char *end, size_t *n)
{
    while (*p < end && (**p == ' ' || **p == '\t')) {
        (*p)++;
    }
    const char *w = *p;
    while (*p < end && **p != ' ' && **p != '\t') {
        (*p)++;
    }
    *n = (size_t)(*p - w);
    return w;
}

static int is_type(const char *w, size_t n)
{
    return n == strlen(MD_SSH_KEY_TYPE) && !memcmp(w, MD_SSH_KEY_TYPE, n);
}

static int parse_line(const char *p, const char *end, struct md_hostkey *k)
{
    size_t n;
    const char *w = word(&p, end, &n);
    if (!is_type(w, n)) {
        w = word(&p, end, &n); /* the first word was a host name */
        if (!is_type(w, n)) {
            return 0;
        }
    }
    w = word(&p, end, &n);
    int bl = md_b64_decode(w, n, k->blob, sizeof k->blob);
    /* The blob names its own type, then the curve. */
    if (bl < 4 + 19 + 4 + 8 || memcmp(k->blob, "\0\0\0\x13" MD_SSH_KEY_TYPE "\0\0\0\x08nistp256", 4 + 19 + 4 + 8)) {
        k->len = 0;
        return 0;
    }
    k->len = (size_t)bl;
    return 1;
}

int md_hostkey_parse(const char *text, size_t len, struct md_hostkey *k)
{
    const char *end = text + len;
    memset(k, 0, sizeof *k);
    while (text < end) {
        const char *nl = memchr(text, '\n', (size_t)(end - text));
        const char *le = nl ? nl : end;
        const char *e = le;
        while (e > text && (e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) {
            e--;
        }
        const char *s = text;
        while (s < e && (*s == ' ' || *s == '\t')) {
            s++;
        }
        if (s < e && *s != '#') {
            return parse_line(s, e, k);
        }
        text = le + 1;
    }
    return 0;
}

size_t md_hostkey_format(const struct md_hostkey *k, char *out, size_t cap)
{
    char b64[MD_SSH_LINE_MAX];
    if (!k->len || !md_b64_encode(k->blob, k->len, b64, sizeof b64)) {
        return 0;
    }
    size_t need = strlen(MD_SSH_KEY_TYPE) + 1 + strlen(b64) + 1;
    if (need + 1 > cap) {
        return 0;
    }
    strcpy(out, MD_SSH_KEY_TYPE " ");
    strcat(out, b64);
    strcat(out, "\n");
    return need;
}

int md_hostkey_equal(const struct md_hostkey *a, const struct md_hostkey *b)
{
    return a->len && a->len == b->len && !memcmp(a->blob, b->blob, a->len);
}
