/*
 * The text formats of docs/SSH_START.md, without any crypto: base64, the
 * public key line for authorized_keys, and host key lines (the known_host
 * file, the `host_key` setting, ssh-keyscan output). Tested on the PC.
 */
#ifndef MD_SSH_H
#define MD_SSH_H

#include <stddef.h>
#include <stdint.h>

#define MD_SSH_KEY_FILE "move-display.key"           /* private, PEM */
#define MD_SSH_PUB_FILE "move-display.key.pub"       /* one authorized_keys line */
#define MD_SSH_KNOWN_HOST_FILE "move-display.known_host"
#define MD_SSH_USER "ableton"
#define MD_SSH_PORT 22
#define MD_SSH_KEY_TYPE "ecdsa-sha2-nistp256"
#define MD_SSH_P256_POINT 65 /* uncompressed: 0x04 || X || Y */
#define MD_SSH_BLOB_MAX 128  /* an ecdsa-sha2-nistp256 blob is 104 bytes */
#define MD_SSH_LINE_MAX 256

/* Base64 (RFC 4648, padded). Returns the length written (NUL added), or 0 if
 * it does not fit. */
size_t md_b64_encode(const uint8_t *in, size_t n, char *out, size_t cap);

/* Decodes n characters; returns the byte count, or -1 if invalid / too big. */
int md_b64_decode(const char *in, size_t n, uint8_t *out, size_t cap);

/* The ssh wire blob of an ECDSA P-256 public key (RFC 5656 section 3.1). */
size_t md_ssh_p256_blob(const uint8_t q[MD_SSH_P256_POINT], uint8_t *blob, size_t cap);

/* "ecdsa-sha2-nistp256 AAAA… <comment>\n" (comment: "move-display-<board>").
 * Returns the length, 0 if it does not fit. */
size_t md_ssh_pub_line(const uint8_t q[MD_SSH_P256_POINT], const char *comment, char *out, size_t cap);

/* A host key: type and blob (only ecdsa-sha2-nistp256 is accepted). */
struct md_hostkey {
    size_t len; /* 0: none */
    uint8_t blob[MD_SSH_BLOB_MAX];
};

/*
 * Parses the first line holding "[hostname] ecdsa-sha2-nistp256 BASE64
 * [comment]" (what ssh-keyscan -t ecdsa prints, or the type and key alone).
 * Blank and '#' lines are skipped. Returns 1 if valid: the blob decodes and
 * names its own type.
 */
int md_hostkey_parse(const char *text, size_t len, struct md_hostkey *k);

/* "ecdsa-sha2-nistp256 BASE64\n" for the known_host file. */
size_t md_hostkey_format(const struct md_hostkey *k, char *out, size_t cap);

int md_hostkey_equal(const struct md_hostkey *a, const struct md_hostkey *b);

#endif
