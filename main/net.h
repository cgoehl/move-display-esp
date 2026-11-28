/*
 * Wi-Fi station through esp_wifi_remote (the C6 co-processor), and the
 * mirror task: find the Move, say HELLO, draw frames (PROTOCOL.md, "Rules:
 * client"), and start the daemon over ssh when it does not answer.
 */
#pragma once

#include "md_cfg.h"

/* Starts Wi-Fi (never writes NVS; wifi.h) and the mirror task. ssh: the
 * daemon may be started over ssh (ssh_start_init succeeded). ap_pass: the
 * own AP's password (wifi_ap_password_load), or NULL. */
void net_start(const struct md_cfg *cfg, int ssh, const char *ap_pass);
