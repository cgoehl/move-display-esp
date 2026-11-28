/*
 * Wi-Fi modes (docs/CONCEPT.md, "Away from home"): a client of the
 * configured network (normal), or the receiver's own access point, either
 * under the configured name and password (so a Move that knows the home
 * network joins by itself; menu only, never at home) or as "move-disp"
 * with the password from the card. With ap_after > 0, a client that finds
 * no network for that long falls back to "move-disp" while it keeps trying
 * as a client, and goes back once the network is there.
 *
 * wlan_poll, and everything that switches, runs in the mirror task;
 * wlan_request may come from any task.
 */
#pragma once

#include <stdint.h>

#include "lwip/inet.h"
#include "md_cfg.h"
#include "md_wifi.h"

enum wlan_mode { WLAN_CLIENT, WLAN_AP_HOME, WLAN_AP_OWN };

/* At boot, before wlan_start: reads move-display.ap, or makes it (first
 * boot). Returns the password, or NULL (no card, cannot write: no own AP). */
const char *wlan_ap_password_load(void);

/* Starts as a client. ap_pass: the own AP's password, or NULL. */
esp_err_t wlan_start(const struct md_cfg *cfg, const char *ap_pass);

/* Ask for a mode (the menu). Applied by the next wlan_poll. */
void wlan_request(enum wlan_mode m);

/* Mirror task, often: applies requests, runs the fallback. */
void wlan_poll(void);

enum wlan_mode wlan_mode(void);
int wlan_fallback(void);        /* the own AP came up by itself */
int wlan_has_own_ap(void);      /* a password for "move-disp" exists */
const char *wlan_ap_password(void);
const char *wlan_ssid(void);    /* the configured network */

/* Ready for the Move: a client with an address, or an AP with a device on it. */
int wlan_link_up(void);

/* Changes on every mode switch: the mirror starts over. */
uint32_t wlan_epoch(void);

/* AP: the address the last device on it got (DHCP), or 0. */
int wlan_ap_client(struct in_addr *out);

/* Up to 4 status lines while not ready (21 characters each). */
int wlan_status_lines(const char *lines[4]);
