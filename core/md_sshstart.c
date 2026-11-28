#include "md_sshstart.h"

#include <string.h>

static const uint32_t backoff_ms[] = {10000, 30000, 60000};

void md_ss_init(struct md_sshstart *s, int enabled, uint64_t now_ms)
{
    memset(s, 0, sizeof *s);
    s->enabled = enabled;
    s->heard_ms = now_ms;
}

void md_ss_link_up(struct md_sshstart *s, uint64_t now_ms)
{
    s->heard_ms = now_ms;
}

void md_ss_heard(struct md_sshstart *s, uint64_t now_ms)
{
    s->heard_ms = now_ms;
    s->have_result = 0;
    s->fails = 0;
    s->next_try_ms = 0;
}

int md_ss_poll(struct md_sshstart *s, uint64_t now_ms)
{
    if (!s->enabled || s->busy || s->gave_up || now_ms < s->heard_ms + MD_SS_SILENT_MS ||
        now_ms < s->next_try_ms) {
        return 0;
    }
    s->busy = 1;
    return 1;
}

void md_ss_done(struct md_sshstart *s, enum md_ss_result r, uint64_t now_ms)
{
    s->busy = 0;
    s->have_result = 1;
    s->result = r;
    s->done_ms = now_ms;
    if (r == MD_SS_HOSTKEY_CHANGED) {
        s->gave_up = 1;
        return;
    }
    if (r == MD_SS_STOPPED) {
        s->next_try_ms = now_ms + MD_SS_STOPPED_RETRY_MS;
        return;
    }
    /* Also after "started": if no picture follows, the next try waits
     * 10 s, 30 s, then 60 s. */
    int i = s->fails < 2 ? s->fails : 2;
    s->next_try_ms = now_ms + backoff_ms[i];
    s->fails++;
}

int md_ss_text(const struct md_sshstart *s, const char *lines[2])
{
    if (s->busy) {
        lines[0] = "ssh port 22:";
        lines[1] = "connecting";
        return 2;
    }
    if (!s->have_result) {
        return 0;
    }
    switch (s->result) {
    case MD_SS_STARTED:
        lines[0] = "ssh: daemon started";
        return 1;
    case MD_SS_RUNNING:
        lines[0] = "ssh: daemon running";
        return 1;
    case MD_SS_STOPPED:
        lines[0] = "ssh: daemon stopped";
        lines[1] = "(Start in the tool)";
        return 2;
    case MD_SS_DAEMON_FAILED:
        lines[0] = "ssh: daemon failed";
        lines[1] = "(see daemon.log)";
        return 2;
    case MD_SS_REFUSED:
        lines[0] = "ssh port 22:";
        lines[1] = "connection refused";
        return 2;
    case MD_SS_TIMEOUT:
        lines[0] = "ssh port 22:";
        lines[1] = "connection timed out";
        return 2;
    case MD_SS_UNREACHABLE:
        lines[0] = "ssh port 22:";
        lines[1] = "no route to host";
        return 2;
    case MD_SS_LOST:
        lines[0] = "ssh: connection lost";
        return 1;
    case MD_SS_AUTH:
        lines[0] = "ssh: publickey denied";
        lines[1] = "add key on the Move";
        return 2;
    case MD_SS_HOSTKEY_CHANGED:
        lines[0] = "ssh: host key changed";
        lines[1] = "del .known_host on SD";
        return 2;
    case MD_SS_HANDSHAKE:
        lines[0] = "ssh: handshake failed";
        return 1;
    case MD_SS_ERROR:
        lines[0] = "ssh: error (see log)";
        return 1;
    }
    return 0;
}

const char *md_ss_result_name(enum md_ss_result r)
{
    static const char *const names[] = {
        "started", "running", "stopped",  "daemon_failed",   "refused",   "timeout",
        "unreachable", "lost", "auth", "hostkey_changed", "handshake", "error",
    };
    return (unsigned)r < sizeof names / sizeof names[0] ? names[r] : "?";
}

int md_ss_logged_in(enum md_ss_result r)
{
    return r == MD_SS_STARTED || r == MD_SS_RUNNING || r == MD_SS_STOPPED || r == MD_SS_DAEMON_FAILED;
}

enum md_ss_result md_ss_parse_word(const char *out, int exit_status)
{
    size_t n = strcspn(out, "\r\n");
    if (n == 7 && !strncmp(out, "started", 7) && exit_status == 0) {
        return MD_SS_STARTED;
    }
    if (n == 7 && !strncmp(out, "running", 7) && exit_status == 0) {
        return MD_SS_RUNNING;
    }
    if (n == 7 && !strncmp(out, "stopped", 7) && exit_status == 0) {
        return MD_SS_STOPPED;
    }
    if (n == 6 && !strncmp(out, "failed", 6)) {
        return MD_SS_DAEMON_FAILED;
    }
    return MD_SS_ERROR; /* an older daemon, or not our forced command */
}
