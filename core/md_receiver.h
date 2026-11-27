/*
 * Client rules of move-display's docs/PROTOCOL.md: HELLO pacing, frame
 * acceptance by session/seq, refresh skipping and the "no signal" state.
 * A port of md-core's receiver.rs (the C3/C6 firmware). Time is passed in
 * as milliseconds so the logic is testable without a clock.
 */
#ifndef MD_RECEIVER_H
#define MD_RECEIVER_H

#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#define MD_HELLO_INTERVAL_MS 1000
#define MD_NO_SIGNAL_MS 3000

enum md_event {
    MD_EV_NONE,      /* nothing to do on the panel */
    MD_EV_DRAW,      /* draw md_receiver.frame now */
    MD_EV_STOPPED,   /* the daemon said STOPPING: show "no signal" */
    MD_EV_NO_SOURCE, /* the daemon has no source (mirror off or segment missing) */
};

struct md_receiver {
    uint32_t own_session;
    int have_daemon;
    uint32_t daemon_session;
    uint32_t daemon_seq; /* last accepted */
    uint32_t drawn_seq;
    uint32_t drawn_t_us;
    uint64_t last_frame_ms;
    int no_signal;
    int want_now;
    int hello_scheduled;
    uint64_t next_hello_ms;
    int shown; /* `frame` is what the panel shows */
    int stale; /* the last frame had SOURCE_STALE */
    uint8_t frame[MD_FRAME_BYTES];
};

void md_receiver_init(struct md_receiver *r, uint32_t own_session);

/* Ms until the next HELLO is due (0 = now). */
uint64_t md_receiver_hello_due_in(const struct md_receiver *r, uint64_t now_ms);

/* Writes the HELLO to send now into buf and returns its length, or 0 if none is due. */
size_t md_receiver_poll_hello(struct md_receiver *r, uint64_t now_ms, const char *name,
                              uint8_t buf[MD_HELLO_MAX_LEN]);

enum md_event md_receiver_on_datagram(struct md_receiver *r, const uint8_t *data, size_t len,
                                      uint64_t now_ms);

/* Call regularly. Returns 1 when frames just stopped for 3 s (reported once). */
int md_receiver_poll_timeout(struct md_receiver *r, uint64_t now_ms);

/* The panel shows something else now (a status screen). */
void md_receiver_panel_overwritten(struct md_receiver *r);

/* The link changed (Wi-Fi reconnect, new address): start over, but keep the
 * daemon's session/seq so stale frames are still dropped. */
void md_receiver_restart(struct md_receiver *r);

/* (int32_t)(a - b) > 0, PROTOCOL.md client rule 1. */
static inline int md_seq_newer(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

#endif
