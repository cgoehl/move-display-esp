/*
 * The firmware's receiver logic on the PC, for the interop test against the
 * real move-display-d daemon: sends HELLOs, counts drawn frames, and writes
 * the last one rendered to a PPM (landscape, as seen on the Tab5).
 *
 * Usage: pc_client HOST PORT SECONDS [OUT.ppm]
 * Prints: draws=N stopped=N no_source=N last=XX (first pixel byte, hex)
 */
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "md_receiver.h"
#include "md_render.h"

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void write_ppm(const char *path, const uint16_t *panel, int rotation)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P6 %d %d 255\n", MD_VIEW_W, MD_VIEW_H);
    for (int vy = 0; vy < MD_VIEW_H; vy++) {
        for (int vx = 0; vx < MD_VIEW_W; vx++) {
            int py = rotation == 180 ? MD_PANEL_H - 1 - vx : vx;
            int px = rotation == 180 ? vy : MD_PANEL_W - 1 - vy;
            uint16_t c = panel[py * MD_PANEL_W + px];
            unsigned char rgb[3] = {(unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 0x3f) << 2),
                                    (unsigned char)((c & 0x1f) << 3)};
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s HOST PORT SECONDS [OUT.ppm]\n", argv[0]);
        return 2;
    }
    struct sockaddr_in dst = {.sin_family = AF_INET, .sin_port = htons((uint16_t)atoi(argv[2]))};
    if (inet_pton(AF_INET, argv[1], &dst.sin_addr) != 1) {
        fprintf(stderr, "bad address %s\n", argv[1]);
        return 2;
    }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        perror("socket");
        return 1;
    }
    struct md_receiver r;
    md_receiver_init(&r, 0x7ab5u | 1);
    uint64_t end = now_ms() + (uint64_t)atoi(argv[3]) * 1000;
    int draws = 0, stopped = 0, no_source = 0;
    uint8_t buf[MD_FRAME_LEN + 1], hello[MD_HELLO_MAX_LEN];
    while (now_ms() < end) {
        size_t n = md_receiver_poll_hello(&r, now_ms(), "move-display-tab5-pc", hello);
        if (n) {
            sendto(s, hello, n, 0, (struct sockaddr *)&dst, sizeof dst);
        }
        uint64_t wait = md_receiver_hello_due_in(&r, now_ms());
        wait = wait < 1 ? 1 : wait > 100 ? 100 : wait;
        struct timeval tv = {.tv_sec = 0, .tv_usec = (suseconds_t)(wait * 1000)};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        ssize_t got = recv(s, buf, sizeof buf, 0);
        if (got > 0) {
            switch (md_receiver_on_datagram(&r, buf, (size_t)got, now_ms())) {
            case MD_EV_DRAW:
                draws++;
                break;
            case MD_EV_STOPPED:
                stopped++;
                break;
            case MD_EV_NO_SOURCE:
                no_source++;
                break;
            case MD_EV_NONE:
                break;
            }
        }
        md_receiver_poll_timeout(&r, now_ms());
    }
    printf("draws=%d stopped=%d no_source=%d last=%02x\n", draws, stopped, no_source, r.frame[0]);
    if (argc > 4) {
        uint16_t *panel = malloc((size_t)MD_PANEL_W * MD_PANEL_H * sizeof *panel);
        uint16_t row[MD_PANEL_W];
        md_render(r.frame, panel, 0, md_rgb565(0xffffff), md_rgb565(0x000000), row);
        write_ppm(argv[4], panel, 0);
        free(panel);
    }
    close(s);
    return 0;
}
