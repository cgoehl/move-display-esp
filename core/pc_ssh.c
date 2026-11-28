/*
 * PC stand-in for the Tab5's ssh start (main/ssh_start.c), on the same
 * md_ssh_client.c, for ssh_interop.sh:
 *
 *   pc_ssh keygen DIR                    write DIR/move-display.key and .pub
 *   pc_ssh start IP PORT USER DIR [PIN]  log in, run the forced command;
 *                                        trust on first use of
 *                                        DIR/move-display.known_host, or
 *                                        PIN (a host_key value) if given
 *
 * `start` prints the result name and the reason, and exits 0.
 */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "md_ssh.h"
#include "md_ssh_client.h"
#include "md_sshstart.h"

static const char *result_name[] = {"started",  "running", "stopped",         "daemon_failed",
                                    "no_answer", "auth",    "hostkey_changed", "error"};

static int read_file(const char *dir, const char *name, char *buf, size_t cap)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        return -2;
    }
    size_t n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';
    return (int)n;
}

/* Create only, like board_sd_write: an existing file is never replaced. */
static int write_new(const char *dir, const char *name, const char *data)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wx");
    if (!f) {
        return -1;
    }
    fputs(data, f);
    return fclose(f);
}

int main(int argc, char **argv)
{
    static char pem[MD_SSHC_PEM_MAX];
    char pub[MD_SSH_LINE_MAX];
    uint8_t q[MD_SSH_P256_POINT];

    if (argc == 3 && !strcmp(argv[1], "keygen")) {
        if (md_sshc_keygen(pem, sizeof pem, q) || !md_ssh_pub_line(q, pub, sizeof pub)) {
            fprintf(stderr, "keygen failed\n");
            return 1;
        }
        if (write_new(argv[2], MD_SSH_KEY_FILE, pem) || write_new(argv[2], MD_SSH_PUB_FILE, pub)) {
            fprintf(stderr, "cannot write the key files\n");
            return 1;
        }
        char path[512];
        snprintf(path, sizeof path, "%s/%s", argv[2], MD_SSH_KEY_FILE);
        chmod(path, 0600); /* for ssh -i in the test */
        return 0;
    }
    if ((argc != 6 && argc != 7) || strcmp(argv[1], "start")) {
        fprintf(stderr, "usage: pc_ssh keygen DIR | start IP PORT USER DIR [HOST_KEY]\n");
        return 2;
    }
    const char *dir = argv[5];
    int n = read_file(dir, MD_SSH_KEY_FILE, pem, sizeof pem);
    if (n < 0 || md_sshc_key_point(pem, (size_t)n, q) || !md_ssh_pub_line(q, pub, sizeof pub)) {
        fprintf(stderr, "no usable %s in %s\n", MD_SSH_KEY_FILE, dir);
        return 1;
    }

    struct md_hostkey expect = {0}, seen;
    if (argc == 7) {
        if (!md_hostkey_parse(argv[6], strlen(argv[6]), &expect)) {
            fprintf(stderr, "bad host key\n");
            return 1;
        }
    } else {
        char kh[MD_SSH_LINE_MAX];
        int kn = read_file(dir, MD_SSH_KNOWN_HOST_FILE, kh, sizeof kh);
        if (kn > 0 && !md_hostkey_parse(kh, (size_t)kn, &expect)) {
            fprintf(stderr, "bad %s\n", MD_SSH_KNOWN_HOST_FILE);
            return 1;
        }
    }

    struct md_sshc_req req = {
        .port = (uint16_t)atoi(argv[3]),
        .user = argv[4],
        .key_pem = pem,
        .pub_line = pub,
        .expect = &expect,
        .timeout_ms = 5000,
    };
    if (inet_pton(AF_INET, argv[2], &req.ip) != 1) {
        fprintf(stderr, "bad IP\n");
        return 2;
    }
    char why[160];
    enum md_ss_result r = md_sshc_start(&req, &seen, why, sizeof why);
    if (argc == 6 && !expect.len && md_ss_logged_in(r)) {
        char line[MD_SSH_LINE_MAX];
        if (md_hostkey_format(&seen, line, sizeof line)) {
            write_new(dir, MD_SSH_KNOWN_HOST_FILE, line);
        }
    }
    printf("%s (%s)\n", result_name[r], why);
    return 0;
}
