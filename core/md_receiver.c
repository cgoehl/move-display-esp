#include "md_receiver.h"

#include <string.h>

static void enter_no_signal(struct md_receiver *r)
{
    r->no_signal = 1;
    r->want_now = 1;
    r->shown = 0;
}

void md_receiver_init(struct md_receiver *r, uint32_t own_session)
{
    memset(r, 0, sizeof *r);
    r->own_session = own_session;
    r->no_signal = 1;
    r->want_now = 1; /* first hello after boot */
}

uint64_t md_receiver_hello_due_in(const struct md_receiver *r, uint64_t now_ms)
{
    if (!r->hello_scheduled || r->next_hello_ms <= now_ms) {
        return 0;
    }
    return r->next_hello_ms - now_ms;
}

size_t md_receiver_poll_hello(struct md_receiver *r, uint64_t now_ms, const char *name,
                              uint8_t buf[MD_HELLO_MAX_LEN])
{
    if (md_receiver_hello_due_in(r, now_ms) > 0) {
        return 0;
    }
    struct md_head h = {
        .type = MD_TYPE_HELLO,
        .flags = r->want_now ? MD_HELLO_WANT_FRAME_NOW : 0,
        .session = r->own_session,
        .seq = r->drawn_seq,
        .t_us = r->drawn_t_us,
    };
    r->want_now = 0;
    r->hello_scheduled = 1;
    r->next_hello_ms = now_ms + MD_HELLO_INTERVAL_MS;
    return md_encode_hello(buf, &h, name);
}

enum md_event md_receiver_on_datagram(struct md_receiver *r, const uint8_t *data, size_t len,
                                      uint64_t now_ms)
{
    struct md_head h;
    if (!md_decode_header(data, len, &h)) {
        return MD_EV_NONE;
    }
    if (h.type == MD_TYPE_STATUS) {
        uint32_t code = md_get_u32(data + MD_HEADER_LEN);
        if (code == MD_STATUS_STOPPING) {
            enter_no_signal(r);
            return MD_EV_STOPPED;
        }
        return code == MD_STATUS_NO_SOURCE ? MD_EV_NO_SOURCE : MD_EV_NONE;
    }
    if (h.type != MD_TYPE_FRAME) {
        return MD_EV_NONE;
    }
    if (r->have_daemon && h.session == r->daemon_session && !md_seq_newer(h.seq, r->daemon_seq)) {
        return MD_EV_NONE; /* older or duplicate */
    }
    const uint8_t *pixels = data + MD_HEADER_LEN;
    r->have_daemon = 1;
    r->daemon_session = h.session;
    r->daemon_seq = h.seq;
    r->drawn_seq = h.seq;
    r->drawn_t_us = h.t_us;
    r->last_frame_ms = now_ms;
    r->stale = (h.flags & MD_FRAME_SOURCE_STALE) != 0;
    int was_no_signal = r->no_signal;
    r->no_signal = 0;
    /* A refresh of what is already on the panel needs no write. */
    if ((h.flags & MD_FRAME_REFRESH) && r->shown && !was_no_signal &&
        !memcmp(pixels, r->frame, MD_FRAME_BYTES)) {
        return MD_EV_NONE;
    }
    memcpy(r->frame, pixels, MD_FRAME_BYTES);
    r->shown = 1;
    return MD_EV_DRAW;
}

int md_receiver_poll_timeout(struct md_receiver *r, uint64_t now_ms)
{
    if (!r->no_signal && now_ms > r->last_frame_ms && now_ms - r->last_frame_ms > MD_NO_SIGNAL_MS) {
        enter_no_signal(r);
        return 1;
    }
    return 0;
}

void md_receiver_panel_overwritten(struct md_receiver *r)
{
    r->shown = 0;
}

void md_receiver_restart(struct md_receiver *r)
{
    enter_no_signal(r);
    r->hello_scheduled = 0;
}
