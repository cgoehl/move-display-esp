/*
 * When to start the daemon over ssh, and what to say about it
 * (docs/SSH_START.md section 4). No I/O: the mirror task reports what it
 * hears and runs an attempt when md_ss_poll says so.
 */
#ifndef MD_SSHSTART_H
#define MD_SSHSTART_H

#include <stdint.h>

#define MD_SS_SILENT_MS 3000       /* HELLOs with no FRAME or STATUS back */
#define MD_SS_STOPPED_RETRY_MS 60000

enum md_ss_result {
    MD_SS_STARTED,         /* the daemon was started */
    MD_SS_RUNNING,         /* it was already running */
    MD_SS_STOPPED,         /* Stop in the tool: it stays off */
    MD_SS_DAEMON_FAILED,   /* the daemon did not start (see its log) */
    MD_SS_REFUSED,         /* TCP 22: connection refused (the host is there) */
    MD_SS_TIMEOUT,         /* TCP 22 connect, or the session, timed out */
    MD_SS_UNREACHABLE,     /* no route to host */
    MD_SS_LOST,            /* connected, then the connection broke */
    MD_SS_AUTH,            /* publickey denied: our key is not (yet) on the Move */
    MD_SS_HOSTKEY_CHANGED, /* not the Move we know: never connect again */
    MD_SS_HANDSHAKE,       /* ssh handshake failed (no common algorithm, no ECDSA host key) */
    MD_SS_ERROR,           /* anything else; keep last */
};

struct md_sshstart {
    int enabled; /* we have a key */
    int busy;    /* an attempt is running */
    int gave_up; /* host key changed */
    int have_result;
    enum md_ss_result result;
    uint64_t heard_ms; /* last FRAME/STATUS, or the link coming up */
    uint64_t next_try_ms;
    uint64_t done_ms;
    int fails; /* attempts in a row not followed by a picture */
};

void md_ss_init(struct md_sshstart *s, int enabled, uint64_t now_ms);

/* The Move's address is (newly) known; the silence count starts now. */
void md_ss_link_up(struct md_sshstart *s, uint64_t now_ms);

/* A FRAME or a STATUS (NO_SOURCE, STOPPING) came: the daemon runs, or just
 * ran. Clears the back-off. */
void md_ss_heard(struct md_sshstart *s, uint64_t now_ms);

/* 1: start an attempt now (then busy until md_ss_done). */
int md_ss_poll(struct md_sshstart *s, uint64_t now_ms);

void md_ss_done(struct md_sshstart *s, enum md_ss_result r, uint64_t now_ms);

/* Up to 2 status lines (21 characters each) about ssh; returns how many. */
int md_ss_text(const struct md_sshstart *s, const char *lines[2]);

/* Short name of a result, for logs. */
const char *md_ss_result_name(enum md_ss_result r);

/* 1 if the result means we logged in and the forced command ran: the host
 * key seen is then the Move's (trust on first use stores it). */
int md_ss_logged_in(enum md_ss_result r);

/* The word `move-display-d --start --auto` prints, as a result. */
enum md_ss_result md_ss_parse_word(const char *out, int exit_status);

#endif
