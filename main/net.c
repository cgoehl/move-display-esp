#include "net.h"

#include <stdio.h>
#include <string.h>

#include "display.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "hal.h"
#include "md_receiver.h"
#include "md_sshstart.h"
#include "menu.h"
#include "ssh_start.h"
#include "wlan.h"

static const char *TAG = "net";

#define RESOLVE_AGAIN_AFTER_NO_SIGNAL_MS 10000
#define AP_RESOLVE_TRIES 3 /* then the device on our AP is taken to be the Move */

static struct md_cfg s_cfg;
static int s_ssh; /* ssh start possible (ssh_start_init) */
static char s_hello_name[MD_HELLO_NAME_MAX + 1]; /* "move-display-<board>" */

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

/* ---- Finding the Move ------------------------------------------------------- */

static int host_is_ip(const char *host, struct in_addr *out)
{
    return inet_aton(host, out) == 1;
}

/* IPv4 literal, or a name looked up through lwIP (mDNS for .local). */
static int resolve(const char *host, struct in_addr *out)
{
    if (host_is_ip(host, out)) {
        return 1;
    }
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) {
        return 0;
    }
    *out = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return 1;
}

/* ---- Mirror ------------------------------------------------------------------ */

static uint8_t s_datagram[MD_FRAME_LEN + 1]; /* +1: oversize datagrams fail decode */
static struct md_receiver s_rx;
static struct md_sshstart s_ss;
static int s_stopping;            /* the daemon's last word was STATUS STOPPING */
static uint64_t s_no_source_ms;   /* last STATUS NO_SOURCE */
static char s_move_ip[16];        /* dotted, "" while unknown */
static uint64_t s_waiting_since;  /* resolved, or last frame */

static void show_lines(const char *const *lines, int n)
{
    display_status(lines, n);
    md_receiver_panel_overwritten(&s_rx);
}

static void show(const char *a, const char *b)
{
    const char *lines[] = {a, b};
    show_lines(lines, b ? 2 : 1);
}

/*
 * No picture: the host (and its address), what UDP says, and what the ssh
 * start is doing about it. One line per layer, in the usual system terms.
 */
static void show_no_signal(void)
{
    const char *lines[5];
    int n = 0;
    struct in_addr ignored;
    lines[n++] = s_cfg.host;
    if (!host_is_ip(s_cfg.host, &ignored)) {
        lines[n++] = s_move_ip;
    }
    if (s_no_source_ms && now_ms() - s_no_source_ms < 2500) {
        lines[n++] = "daemon: no source";
        lines[n++] = "Mirror Display off?";
    } else {
        if (s_stopping) {
            lines[n++] = "daemon sent STOPPING";
        } else {
            lines[n++] = now_ms() - s_waiting_since < MD_NO_SIGNAL_MS ? "udp 7690: waiting" : "udp 7690: no reply";
        }
        n += md_ss_text(&s_ss, lines + n);
    }
    show_lines(lines, n);
}

/* Handles one datagram from the Move; returns 1 if a frame is to be drawn. */
static int handle(size_t n)
{
    struct md_head h;
    /* Any FRAME or STATUS: the daemon runs (or just stopped), no ssh needed. */
    if (md_decode_header(s_datagram, n, &h) && (h.type == MD_TYPE_FRAME || h.type == MD_TYPE_STATUS)) {
        md_ss_heard(&s_ss, now_ms());
    }
    switch (md_receiver_on_datagram(&s_rx, s_datagram, n, now_ms())) {
    case MD_EV_DRAW:
        s_stopping = 0;
        s_no_source_ms = 0;
        s_waiting_since = now_ms();
        return 1;
    case MD_EV_STOPPED:
        ESP_LOGI(TAG, "mirror: daemon sent STOPPING");
        s_stopping = 1;
        s_waiting_since = now_ms();
        return 0;
    case MD_EV_NO_SOURCE:
        s_no_source_ms = now_ms();
        return 0;
    case MD_EV_NONE:
        return 0;
    }
    return 0;
}

static void mirror_task(void *arg)
{
    (void)arg;
    md_receiver_init(&s_rx, esp_random() | 1); /* never 0 */
    md_ss_init(&s_ss, s_ssh, now_ms());
    uint64_t no_signal_since = now_ms();

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in local = {.sin_family = AF_INET, .sin_port = 0, .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (sock < 0 || bind(sock, (struct sockaddr *)&local, sizeof local) < 0) {
        show("internal error", "UDP socket");
        vTaskDelete(NULL);
        return;
    }

    for (;;) {
        /* 1. Network up: a client with an address, or our AP with a device on it. */
        while (!wlan_link_up()) {
            wlan_poll();
            if (!menu_service()) {
                const char *lines[4];
                show_lines(lines, wlan_status_lines(lines));
            }
            display_service();
            display_dim(s_cfg.dim_after_s > 0 && now_ms() - no_signal_since > (uint64_t)s_cfg.dim_after_s * 1000);
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        uint32_t epoch = wlan_epoch();

        /* 2. Find the Move. A look-up again after no signal keeps the
         * screen as it is unless it fails. */
        struct in_addr move_ip;
        int found = 0;
        if (!s_move_ip[0] && !menu_service()) {
            show("resolving", s_cfg.host);
        }
        for (int tries = 1; wlan_link_up() && wlan_epoch() == epoch; tries++) {
            if (resolve(s_cfg.host, &move_ip)) {
                found = 1;
                break;
            }
            /* On our own AP the Move may not answer mDNS (yet): the
             * device that took an address from us is the Move. */
            if (tries >= AP_RESOLVE_TRIES && wlan_ap_client(&move_ip)) {
                ESP_LOGI(TAG, "mirror: %s not resolved, using the device on our AP", s_cfg.host);
                found = 1;
                break;
            }
            ESP_LOGI(TAG, "mirror: %s not resolved", s_cfg.host);
            wlan_poll();
            if (!menu_service()) {
                show(s_cfg.host, "name not resolved");
            }
            display_service();
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        if (!found) {
            continue;
        }
        ESP_LOGI(TAG, "mirror: %s is %s", s_cfg.host, inet_ntoa(move_ip));
        snprintf(s_move_ip, sizeof s_move_ip, "%s", inet_ntoa(move_ip));
        struct sockaddr_in dest = {.sin_family = AF_INET, .sin_port = htons(MD_PORT), .sin_addr = move_ip};
        md_receiver_restart(&s_rx);
        md_ss_link_up(&s_ss, now_ms());
        display_forget_status();
        uint64_t resolved_at = now_ms();
        if (s_rx.no_signal) {
            s_waiting_since = resolved_at;
        }
        no_signal_since = no_signal_since ? no_signal_since : now_ms();

        /* 3. Mirror until the link drops, the mode changes, or the Move
         * should be looked up again. */
        while (wlan_link_up() && wlan_epoch() == epoch) {
            wlan_poll();
            int menu = menu_service();
            if (menu) {
                md_receiver_panel_overwritten(&s_rx); /* redraw the picture once it closes */
            }
            uint8_t hello[MD_HELLO_MAX_LEN];
            size_t hn = md_receiver_poll_hello(&s_rx, now_ms(), s_hello_name, hello);
            if (hn) {
                sendto(sock, hello, hn, 0, (struct sockaddr *)&dest, sizeof dest);
            }
            uint64_t wait = md_receiver_hello_due_in(&s_rx, now_ms());
            wait = wait < 1 ? 1 : wait > 100 ? 100 : wait;
            struct timeval tv = {.tv_sec = 0, .tv_usec = (long)wait * 1000};
            setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

            int draw = 0;
            struct sockaddr_in from;
            socklen_t fl = sizeof from;
            int n = recvfrom(sock, s_datagram, sizeof s_datagram, 0, (struct sockaddr *)&from, &fl);
            /* Newest frame wins: take whatever else is queued, then draw once. */
            while (n > 0) {
                if (from.sin_addr.s_addr == move_ip.s_addr) { /* only the Move we said hello to */
                    draw |= handle((size_t)n);
                }
                fl = sizeof from;
                n = recvfrom(sock, s_datagram, sizeof s_datagram, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
            }
            if (draw && !s_rx.no_signal && !menu) {
                display_frame(s_rx.frame);
                no_signal_since = 0;
                display_dim(0);
            }
            display_service();
            if (md_receiver_poll_timeout(&s_rx, now_ms())) {
                ESP_LOGI(TAG, "mirror: udp %d: no reply for %d ms", MD_PORT, MD_NO_SIGNAL_MS);
            }
            /* The daemon does not answer: start it over ssh (SSH_START.md). */
            enum md_ss_result ssr;
            if (ssh_start_take_result(&ssr)) {
                md_ss_done(&s_ss, ssr, now_ms());
            }
            if (md_ss_poll(&s_ss, now_ms())) {
                ESP_LOGI(TAG, "mirror: no reply on udp %d, starting the daemon over ssh", MD_PORT);
                ssh_start_request(move_ip.s_addr);
            }
            if (s_rx.no_signal) {
                if (!no_signal_since) {
                    no_signal_since = now_ms();
                }
                uint64_t for_ms = now_ms() - no_signal_since;
                if (!menu) {
                    show_no_signal();
                }
                display_dim(s_cfg.dim_after_s > 0 && for_ms > (uint64_t)s_cfg.dim_after_s * 1000);
                /* The Move's address may have changed (DHCP): look it up
                 * again, at most every 10 s. */
                struct in_addr ignored;
                if (!host_is_ip(s_cfg.host, &ignored) && for_ms > RESOLVE_AGAIN_AFTER_NO_SIGNAL_MS &&
                    now_ms() - resolved_at > RESOLVE_AGAIN_AFTER_NO_SIGNAL_MS) {
                    break;
                }
            }
        }
        md_receiver_restart(&s_rx);
    }
}

void net_start(const struct md_cfg *cfg, int ssh, const char *ap_pass)
{
    s_cfg = *cfg;
    s_ssh = ssh;
    snprintf(s_hello_name, sizeof s_hello_name, "move-display-%s", hal_board_name());
    esp_err_t err = wlan_start(cfg, ap_pass);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi: %s", esp_err_to_name(err));
        show("Wi-Fi init failed", esp_err_to_name(err));
        return;
    }
    xTaskCreate(mirror_task, "mirror", 6144, NULL, 5, NULL);
}
