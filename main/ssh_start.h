/*
 * Starting the daemon over ssh (docs/SSH_START.md): the key files on the
 * SD card, and a task that runs one md_sshc_start at a time so the mirror
 * task keeps sending HELLOs meanwhile.
 */
#pragma once

#include <stdint.h>

#include "md_cfg.h"
#include "md_sshstart.h"

/*
 * At boot, before Wi-Fi: reads move-display.key, or creates it and
 * move-display.key.pub on the card (first boot); writes the .pub again if
 * only it is missing; reads move-display.known_host unless cfg pins a
 * host_key. Starts the task. Returns 1 if ssh start is possible.
 */
int ssh_start_init(const struct md_cfg *cfg);

/* Starts one attempt against the Move at `ip` (network byte order). */
void ssh_start_request(uint32_t ip);

/* 1 and *r once an attempt has finished. */
int ssh_start_take_result(enum md_ss_result *r);
