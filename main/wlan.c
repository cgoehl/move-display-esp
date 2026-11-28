#include "wlan.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "hal.h"

static const char *TAG = "wifi";

#define RECONNECT_DELAY_US (2 * 1000 * 1000)
#define AP_MAX_STATIONS 4

static struct md_cfg s_cfg;
static char s_ap_pass[MD_WIFI_PASS_MAX + 1];
static int s_have_ap_pass;
static esp_netif_t *s_sta_netif, *s_ap_netif;
static esp_timer_handle_t s_reconnect;

/* Written by the event handler, read by the mirror task. */
static volatile int s_sta_up;
static volatile int s_sta_reason;
static volatile int s_sta_failed; /* tried and failed since the mode started */
static volatile int s_ap_up;
static volatile int s_ap_stations;
static volatile uint32_t s_ap_client_ip; /* network order, 0: none */

/* Mirror task only (but read anywhere). */
static volatile enum wlan_mode s_mode = WLAN_CLIENT;
static volatile int s_fallback;
static volatile int s_has_sta = 1; /* the mode includes the station */
static volatile uint32_t s_epoch;
static volatile int s_request = -1;
static int64_t s_sta_down_since_us;

static int64_t now_us(void)
{
    return esp_timer_get_time();
}

/* ---- the own AP's password ---------------------------------------------- */

const char *wlan_ap_password_load(void)
{
    char text[64];
    int n = hal_storage_read(MD_WIFI_AP_PASS_FILE, text, sizeof text);
    if (n >= 0) {
        if (md_wifi_pass_parse(text, (size_t)n, s_ap_pass)) {
            s_have_ap_pass = 1;
            return s_ap_pass;
        }
        ESP_LOGW(TAG, "%s: no 8..63 character password on its first line: no own AP", MD_WIFI_AP_PASS_FILE);
        return NULL;
    }
    if (n != -2) {
        ESP_LOGW(TAG, "cannot read %s (%d): no own AP", MD_WIFI_AP_PASS_FILE, n);
        return NULL;
    }
    uint8_t rnd[64];
    char pw[MD_WIFI_AP_PASS_LEN + 1];
    do {
        esp_fill_random(rnd, sizeof rnd); /* the hardware RNG, as for the ssh key */
    } while (!md_wifi_pass_from_random(rnd, sizeof rnd, pw));
    char line[MD_WIFI_AP_PASS_LEN + 2];
    snprintf(line, sizeof line, "%s\n", pw);
    int w = hal_storage_write_new(MD_WIFI_AP_PASS_FILE, line, strlen(line));
    memset(rnd, 0, sizeof rnd);
    if (w != 0) {
        ESP_LOGW(TAG, "cannot write %s (%d): no own AP", MD_WIFI_AP_PASS_FILE, w);
        return NULL;
    }
    ESP_LOGI(TAG, "wrote %s (the password of \"%s\")", MD_WIFI_AP_PASS_FILE, MD_WIFI_AP_SSID);
    memcpy(s_ap_pass, pw, sizeof pw);
    s_have_ap_pass = 1;
    return s_ap_pass;
}

/* ---- events ----------------------------------------------------------------- */

static void reconnect_cb(void *arg)
{
    (void)arg;
    if (s_has_sta) {
        esp_wifi_connect();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "connecting to \"%s\"", s_cfg.ssid);
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        s_sta_reason = d ? d->reason : 0;
        ESP_LOGW(TAG, "disconnected (reason %d)", s_sta_reason);
        if (s_sta_up) {
            s_sta_down_since_us = now_us();
        }
        s_sta_up = 0;
        s_sta_failed = 1;
        esp_timer_stop(s_reconnect);
        esp_timer_start_once(s_reconnect, RECONNECT_DELAY_US);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "up, " IPSTR, IP2STR(&e->ip_info.ip));
        s_sta_up = 1;
        s_sta_failed = 0;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (s_sta_up) {
            s_sta_down_since_us = now_us();
        }
        s_sta_up = 0;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        ESP_LOGI(TAG, "access point up");
        s_ap_up = 1;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STOP) {
        s_ap_up = 0;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        s_ap_stations = s_ap_stations + 1;
        ESP_LOGI(TAG, "a device joined the access point (%d)", s_ap_stations);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        s_ap_stations = s_ap_stations > 0 ? s_ap_stations - 1 : 0;
        ESP_LOGI(TAG, "a device left the access point (%d)", s_ap_stations);
    } else if (base == IP_EVENT && id == IP_EVENT_AP_STAIPASSIGNED) {
        const ip_event_ap_staipassigned_t *e = data;
        s_ap_client_ip = e->ip.addr;
        ESP_LOGI(TAG, "access point: a device got " IPSTR, IP2STR(&e->ip));
    }
}

/* ---- modes ------------------------------------------------------------------- */

static void sta_config(void)
{
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, s_cfg.ssid, strlen(s_cfg.ssid)); /* up to 32 bytes, no NUL needed */
    memcpy(wc.sta.password, s_cfg.pass, strlen(s_cfg.pass));
    wc.sta.threshold.authmode = s_cfg.pass[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    esp_wifi_set_config(WIFI_IF_STA, &wc);
}

static void ap_config(const char *ssid, const char *pass)
{
    wifi_config_t wc = {0};
    size_t sl = strlen(ssid);
    memcpy(wc.ap.ssid, ssid, sl);
    wc.ap.ssid_len = (uint8_t)sl;
    memcpy(wc.ap.password, pass, strlen(pass));
    /* WPA2: what a Move that knows a WPA2/WPA3 home network accepts too. */
    wc.ap.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.ap.max_connection = AP_MAX_STATIONS;
    wc.ap.channel = 6;
    wc.ap.pmf_cfg.capable = true;
    esp_wifi_set_config(WIFI_IF_AP, &wc);
}

static void apply(enum wlan_mode m, int fallback)
{
    static const char *const names[] = {"client", "AP (home network)", "AP " MD_WIFI_AP_SSID};
    ESP_LOGI(TAG, "mode: %s%s", names[m], fallback ? " (fallback, still trying as a client)" : "");
    esp_timer_stop(s_reconnect);
    s_has_sta = 0; /* no reconnects while switching */
    esp_wifi_stop();
    s_sta_up = 0;
    s_sta_failed = 0;
    s_ap_up = 0;
    s_ap_stations = 0;
    s_ap_client_ip = 0;
    s_mode = m;
    s_fallback = fallback;
    s_sta_down_since_us = now_us();

    int sta = m == WLAN_CLIENT || fallback;
    int ap = m != WLAN_CLIENT;
    esp_wifi_set_mode(sta && ap ? WIFI_MODE_APSTA : ap ? WIFI_MODE_AP : WIFI_MODE_STA);
    if (sta) {
        sta_config();
    }
    if (m == WLAN_AP_HOME) {
        ap_config(s_cfg.ssid, s_cfg.pass);
    } else if (m == WLAN_AP_OWN) {
        ap_config(MD_WIFI_AP_SSID, s_ap_pass);
    }
    /* mDNS and the default route go where the Move is. */
    esp_netif_set_default_netif(ap ? s_ap_netif : s_sta_netif);
    s_has_sta = sta;
    esp_wifi_start();
    /* The largest single latency factor on this path (PROTOCOL.md). */
    esp_wifi_set_ps(WIFI_PS_NONE);
    s_epoch = s_epoch + 1;
}

esp_err_t wlan_start(const struct md_cfg *cfg, const char *ap_pass)
{
    s_cfg = *cfg;
    if (ap_pass && ap_pass != s_ap_pass) {
        snprintf(s_ap_pass, sizeof s_ap_pass, "%s", ap_pass);
        s_have_ap_pass = 1;
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();
    const esp_timer_create_args_t t = {.callback = reconnect_cb, .name = "wifi-reconnect"};
    ESP_ERROR_CHECK(esp_timer_create(&t, &s_reconnect));

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "esp_wifi_init");
    /* Never write the flash: Launcher and other apps own the NVS. */
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "wifi storage");
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    apply(WLAN_CLIENT, 0);
    return ESP_OK;
}

void wlan_request(enum wlan_mode m)
{
    s_request = (int)m;
}

void wlan_poll(void)
{
    int r = s_request;
    if (r >= 0) {
        s_request = -1;
        if (r == WLAN_AP_OWN && !s_have_ap_pass) {
            ESP_LOGW(TAG, "no password for \"%s\" (see %s)", MD_WIFI_AP_SSID, MD_WIFI_AP_PASS_FILE);
        } else if ((enum wlan_mode)r != s_mode || s_fallback) {
            apply((enum wlan_mode)r, 0);
            return;
        }
    }
    if (s_mode == WLAN_CLIENT && !s_sta_up && s_have_ap_pass && s_cfg.ap_after_s > 0 &&
        now_us() - s_sta_down_since_us > (int64_t)s_cfg.ap_after_s * 1000000) {
        ESP_LOGI(TAG, "\"%s\" not there for %d s", s_cfg.ssid, s_cfg.ap_after_s);
        apply(WLAN_AP_OWN, 1);
    } else if (s_fallback && s_sta_up) {
        ESP_LOGI(TAG, "\"%s\" is back", s_cfg.ssid);
        apply(WLAN_CLIENT, 0);
    }
}

enum wlan_mode wlan_mode(void)
{
    return s_mode;
}

int wlan_fallback(void)
{
    return s_fallback;
}

int wlan_has_own_ap(void)
{
    return s_have_ap_pass;
}

const char *wlan_ssid(void)
{
    return s_cfg.ssid;
}

const char *wlan_ap_password(void)
{
    return s_have_ap_pass ? s_ap_pass : "";
}

int wlan_link_up(void)
{
    return s_mode == WLAN_CLIENT ? s_sta_up : s_ap_up && s_ap_stations > 0;
}

uint32_t wlan_epoch(void)
{
    return s_epoch;
}

int wlan_ap_client(struct in_addr *out)
{
    uint32_t a = s_ap_client_ip;
    if (s_mode == WLAN_CLIENT || !a) {
        return 0;
    }
    out->s_addr = a;
    return 1;
}

/* The last disconnect reason, in the driver's terms. */
static const char *sta_problem(void)
{
    static char buf[24];
    switch (s_sta_reason) {
    case WIFI_REASON_NO_AP_FOUND:
        return "Wi-Fi: AP not found";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
        return "Wi-Fi: auth failed";
    default:
        snprintf(buf, sizeof buf, "Wi-Fi: reason %d", s_sta_reason);
        return buf;
    }
}

int wlan_status_lines(const char *lines[4])
{
    static char l1[24], l2[24];
    int n = 0;
    if (s_mode == WLAN_CLIENT) {
        lines[n++] = s_sta_failed ? sta_problem() : "Wi-Fi: connecting";
        lines[n++] = s_cfg.ssid;
        if (s_have_ap_pass && s_cfg.ap_after_s > 0) {
            int64_t left = (int64_t)s_cfg.ap_after_s - (now_us() - s_sta_down_since_us) / 1000000;
            snprintf(l2, sizeof l2, "own AP in %d s", (int)(left > 0 ? left : 0));
            lines[n++] = l2;
        }
        return n;
    }
    if (s_mode == WLAN_AP_OWN) {
        lines[n++] = "AP: " MD_WIFI_AP_SSID;
        snprintf(l1, sizeof l1, "pw: %.17s", s_ap_pass); /* a longer own one is cut on screen */
        lines[n++] = l1;
    } else {
        snprintf(l1, sizeof l1, "AP: %.17s", s_cfg.ssid);
        lines[n++] = l1;
        lines[n++] = "(the home network)";
    }
    lines[n++] = s_ap_up ? "join it on the Move" : "AP: starting";
    if (s_fallback) {
        lines[n++] = "(no home Wi-Fi)";
    }
    return n;
}
