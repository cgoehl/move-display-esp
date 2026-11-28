/*
 * The ssh side of docs/SSH_START.md: the key pair, and one login that runs
 * the Move's forced command (move-display-d --start --auto). libssh2 and
 * mbedTLS over BSD sockets, no ESP-IDF API, so the same file is built on
 * the PC and run against a real sshd (make -C core ssh-interop).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "md_ssh.h"
#include "md_sshstart.h"

#define MD_SSHC_PEM_MAX 512 /* a P-256 SEC1 PEM is about 230 bytes */

/* A new ECDSA P-256 key: PEM ("EC PRIVATE KEY") into pem, the public point
 * into q. Returns 0 on success. */
int md_sshc_keygen(char *pem, size_t cap, uint8_t q[MD_SSH_P256_POINT]);

/* The public point of a PEM P-256 private key; 0 on success, -1 if it is
 * not one. */
int md_sshc_key_point(const char *pem, size_t len, uint8_t q[MD_SSH_P256_POINT]);

struct md_sshc_req {
    uint32_t ip; /* IPv4, network byte order */
    uint16_t port;
    const char *user;
    const char *key_pem; /* NUL-terminated */
    const char *pub_line; /* NUL-terminated authorized_keys line */
    const struct md_hostkey *expect; /* len 0: accept any (trust on first use) */
    int timeout_ms;
};

/*
 * Connects, checks the host key, logs in with the key and runs the forced
 * command. *seen gets the server's host key once known. `why` gets a short
 * reason for the log.
 */
enum md_ss_result md_sshc_start(const struct md_sshc_req *r, struct md_hostkey *seen, char *why,
                                size_t why_len);
