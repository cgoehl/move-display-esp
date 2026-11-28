#include "md_ssh_client.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <netinet/in.h>

#include "libssh2.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/pk.h"

/* ---- keys -------------------------------------------------------------------- */

struct rng {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
};

static int rng_init(struct rng *r)
{
    static const char pers[] = "move-display-tab5";
    mbedtls_entropy_init(&r->entropy);
    mbedtls_ctr_drbg_init(&r->drbg);
    return mbedtls_ctr_drbg_seed(&r->drbg, mbedtls_entropy_func, &r->entropy, (const unsigned char *)pers,
                                 sizeof pers - 1);
}

static void rng_free(struct rng *r)
{
    mbedtls_ctr_drbg_free(&r->drbg);
    mbedtls_entropy_free(&r->entropy);
}

static int point_of(mbedtls_pk_context *pk, uint8_t q[MD_SSH_P256_POINT])
{
    if (mbedtls_pk_get_type(pk) != MBEDTLS_PK_ECKEY) {
        return -1;
    }
    const mbedtls_ecp_keypair *kp = mbedtls_pk_ec(*pk);
    size_t olen = 0;
    if (mbedtls_ecp_keypair_get_group_id(kp) != MBEDTLS_ECP_DP_SECP256R1 ||
        mbedtls_ecp_write_public_key(kp, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, q, MD_SSH_P256_POINT) != 0 ||
        olen != MD_SSH_P256_POINT) {
        return -1;
    }
    return 0;
}

int md_sshc_keygen(char *pem, size_t cap, uint8_t q[MD_SSH_P256_POINT])
{
    struct rng r;
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    int err = rng_init(&r);
    if (!err) {
        err = mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    }
    if (!err) {
        err = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), mbedtls_ctr_drbg_random, &r.drbg);
    }
    if (!err) {
        err = mbedtls_pk_write_key_pem(&pk, (unsigned char *)pem, cap);
    }
    if (!err) {
        err = point_of(&pk, q);
    }
    mbedtls_pk_free(&pk);
    rng_free(&r);
    return err ? -1 : 0;
}

int md_sshc_key_point(const char *pem, size_t len, uint8_t q[MD_SSH_P256_POINT])
{
    struct rng r;
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    /* PEM parsing wants the terminating NUL counted. */
    int err = rng_init(&r);
    if (!err) {
        err = mbedtls_pk_parse_key(&pk, (const unsigned char *)pem, len + 1, NULL, 0, mbedtls_ctr_drbg_random,
                                   &r.drbg);
    }
    if (!err) {
        err = point_of(&pk, q);
    }
    mbedtls_pk_free(&pk);
    rng_free(&r);
    return err ? -1 : 0;
}

/* ---- one login --------------------------------------------------------------- */

static int connect_timeout(uint32_t ip, uint16_t port, int timeout_ms)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        return -1;
    }
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port)};
    a.sin_addr.s_addr = ip;
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, fl | O_NONBLOCK);
    int rc = connect(s, (struct sockaddr *)&a, sizeof a);
    if (rc < 0 && errno == EINPROGRESS) {
        fd_set w;
        FD_ZERO(&w);
        FD_SET(s, &w);
        struct timeval tv = {.tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000};
        int soerr = ETIMEDOUT;
        socklen_t sl = sizeof soerr;
        if (select(s + 1, NULL, &w, NULL, &tv) == 1 && getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0) {
            soerr = errno;
        }
        rc = soerr ? -1 : 0;
        errno = soerr;
    }
    if (rc < 0) {
        int e = errno;
        close(s);
        errno = e;
        return -1;
    }
    fcntl(s, F_SETFL, fl); /* libssh2 sets its own mode and restores it */
    return s;
}

static void set_why(char *why, size_t n, const char *what, LIBSSH2_SESSION *s)
{
    char *msg = NULL;
    if (s) {
        libssh2_session_last_error(s, &msg, NULL, 0);
    }
    snprintf(why, n, "%s%s%s", what, msg && *msg ? ": " : "", msg ? msg : "");
}

/* A failed TCP connect, by errno. lwIP reports a refused connect (RST to
 * our SYN) as ECONNRESET. */
static enum md_ss_result connect_result(int e)
{
    switch (e) {
    case ECONNREFUSED:
    case ECONNRESET:
        return MD_SS_REFUSED;
    case ETIMEDOUT:
        return MD_SS_TIMEOUT;
    case EHOSTUNREACH:
    case ENETUNREACH:
#ifdef EHOSTDOWN
    case EHOSTDOWN:
#endif
        return MD_SS_UNREACHABLE;
    default:
        return MD_SS_ERROR;
    }
}

/* A libssh2 error once connected: timeout, the link broke, or `other`. */
static enum md_ss_result session_result(int rc, enum md_ss_result other)
{
    switch (rc) {
    case LIBSSH2_ERROR_TIMEOUT:
    case LIBSSH2_ERROR_SOCKET_TIMEOUT:
        return MD_SS_TIMEOUT;
    case LIBSSH2_ERROR_SOCKET_NONE:
    case LIBSSH2_ERROR_SOCKET_SEND:
    case LIBSSH2_ERROR_SOCKET_RECV:
    case LIBSSH2_ERROR_SOCKET_DISCONNECT:
    case LIBSSH2_ERROR_BANNER_RECV:
        return MD_SS_LOST;
    default:
        return other;
    }
}

enum md_ss_result md_sshc_start(const struct md_sshc_req *r, struct md_hostkey *seen, char *why,
                                size_t why_len)
{
    static int inited;
    enum md_ss_result res = MD_SS_ERROR;
    LIBSSH2_SESSION *s = NULL;
    LIBSSH2_CHANNEL *ch = NULL;
    char out[64];
    size_t out_len = 0;

    memset(seen, 0, sizeof *seen);
    snprintf(why, why_len, "?");
    if (!inited) {
        if (libssh2_init(0) != 0) {
            snprintf(why, why_len, "libssh2_init");
            return MD_SS_ERROR;
        }
        inited = 1;
    }
    int sock = connect_timeout(r->ip, r->port, r->timeout_ms);
    if (sock < 0) {
        int e = errno;
        snprintf(why, why_len, "connect: %s", strerror(e));
        return connect_result(e);
    }
    s = libssh2_session_init();
    if (!s) {
        snprintf(why, why_len, "out of memory");
        goto done;
    }
    libssh2_session_set_blocking(s, 1);
    libssh2_session_set_timeout(s, r->timeout_ms);
    /* Only the host key type we can store and compare. */
    libssh2_session_method_pref(s, LIBSSH2_METHOD_HOSTKEY, MD_SSH_KEY_TYPE);

    int rc = libssh2_session_handshake(s, sock);
    if (rc) {
        set_why(why, why_len, "handshake", s);
        res = session_result(rc, MD_SS_HANDSHAKE);
        goto done;
    }

    size_t hl = 0;
    int ht = 0;
    const char *hk = libssh2_session_hostkey(s, &hl, &ht);
    if (!hk || ht != LIBSSH2_HOSTKEY_TYPE_ECDSA_256 || hl > sizeof seen->blob) {
        snprintf(why, why_len, "no ecdsa-sha2-nistp256 host key");
        res = MD_SS_HANDSHAKE;
        goto done;
    }
    memcpy(seen->blob, hk, hl);
    seen->len = hl;
    if (r->expect && r->expect->len && !md_hostkey_equal(r->expect, seen)) {
        snprintf(why, why_len, "host key does not match");
        res = MD_SS_HOSTKEY_CHANGED;
        goto done;
    }

    rc = libssh2_userauth_publickey_frommemory(s, r->user, strlen(r->user), r->pub_line, strlen(r->pub_line),
                                               r->key_pem, strlen(r->key_pem), NULL);
    if (rc) {
        set_why(why, why_len, "auth", s);
        res = rc == LIBSSH2_ERROR_AUTHENTICATION_FAILED || rc == LIBSSH2_ERROR_PUBLICKEY_UNVERIFIED
                  ? MD_SS_AUTH
                  : session_result(rc, MD_SS_ERROR);
        goto done;
    }

    ch = libssh2_channel_open_session(s);
    /* The Move ignores what we ask for: the key's forced command runs. */
    if (!ch || (rc = libssh2_channel_exec(ch, "start")) != 0) {
        set_why(why, why_len, "exec", s);
        res = session_result(ch ? rc : libssh2_session_last_errno(s), MD_SS_ERROR);
        goto done;
    }
    for (;;) {
        char buf[64];
        ssize_t n = libssh2_channel_read(ch, buf, sizeof buf);
        if (n < 0) {
            set_why(why, why_len, "read", s);
            res = session_result((int)n, MD_SS_ERROR);
            goto done;
        }
        if (n == 0) {
            break;
        }
        size_t take = (size_t)n < sizeof out - 1 - out_len ? (size_t)n : sizeof out - 1 - out_len;
        memcpy(out + out_len, buf, take);
        out_len += take;
    }
    out[out_len] = '\0';
    libssh2_channel_close(ch);
    libssh2_channel_wait_closed(ch);
    int status = libssh2_channel_get_exit_status(ch);
    res = md_ss_parse_word(out, status);
    snprintf(why, why_len, "exit %d, \"%.*s\"", status, (int)strcspn(out, "\r\n"), out);

done:
    if (ch) {
        libssh2_channel_free(ch);
    }
    if (s) {
        libssh2_session_disconnect(s, "bye");
        libssh2_session_free(s);
    }
    close(sock);
    return res;
}
