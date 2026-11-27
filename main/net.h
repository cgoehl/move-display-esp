/*
 * Wi-Fi station through esp_wifi_remote (the C6 co-processor), and the
 * mirror task: find the Move, say HELLO, draw frames (PROTOCOL.md, "Rules:
 * client").
 */
#pragma once

#include "md_cfg.h"

/* Starts Wi-Fi (never writes NVS) and the mirror task. */
void net_start(const struct md_cfg *cfg);
