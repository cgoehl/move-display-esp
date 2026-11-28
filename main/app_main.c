/*
 * move-display-esp: shows the Ableton Move's screen on an ESP-IDF board
 * (hal.h; boards/<board>).
 *
 * Boot: the board, its panel, settings and the ssh key from its storage,
 * then touch, Wi-Fi and the mirror task. Writes nothing to the flash; to
 * storage only its own key files, once (docs/CONCEPT.md, "Constraints").
 */
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal.h"
#include "md_cfg.h"
#include "net.h"
#include "ssh_start.h"
#include "touch.h"
#include "wlan.h"

static const char *TAG = "main";

static char s_cfg_text[MD_CFG_MAX_BYTES];

static void halt(void)
{
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

static void status(const char *a, const char *b, const char *c, const char *d)
{
    const char *lines[] = {a, b, c, d};
    int n = d ? 4 : c ? 3 : b ? 2 : 1;
    display_status(lines, n);
}

/* Reads and parses the settings; on failure shows why and returns 0. */
static int load_config(struct md_cfg *cfg)
{
    md_cfg_defaults(cfg);
    int n = hal_storage_read(MD_CFG_FILE, s_cfg_text, sizeof s_cfg_text);
    if (n == -1) {
        status("move-display", "no SD card", "insert one with", MD_CFG_FILE);
        return 0;
    }
    if (n == -2) {
        status("move-display", "SD card has no", MD_CFG_FILE, "(see README)");
        return 0;
    }
    if (n < 0) {
        status("move-display", MD_CFG_FILE ":", "too big or unreadable", NULL);
        return 0;
    }
    char err[32];
    int line = md_cfg_parse(cfg, s_cfg_text, (size_t)n, err, sizeof err);
    memset(s_cfg_text, 0, sizeof s_cfg_text); /* holds the password */
    if (line != 0) {
        char where[24];
        if (line > 0) {
            snprintf(where, sizeof where, "line %d:", line);
        } else {
            snprintf(where, sizeof where, "%s", "");
        }
        ESP_LOGW(TAG, "config: %s %s", where, err);
        status("move-display.cfg", where, err, "fix it, then reset");
        return 0;
    }
    ESP_LOGI(TAG, "config: ssid \"%s\", host %s, rotation %d", cfg->ssid, cfg->host, cfg->rotation);
    return 1;
}

void app_main(void)
{
    ESP_LOGI(TAG, "move-display-esp %s, board %s", esp_app_get_description()->version, hal_board_name());

    if (hal_init() != ESP_OK) {
        ESP_LOGE(TAG, "board init failed");
    }
    /* Defaults until the card is read, so the first screens are visible. */
    struct md_cfg cfg;
    md_cfg_defaults(&cfg);
    if (hal_display_init(cfg.rotation) != ESP_OK) {
        ESP_LOGE(TAG, "panel init failed");
        halt();
    }
    display_init(&cfg);
    status("move-display", "reading SD card", NULL, NULL);

    if (!load_config(&cfg)) {
        halt();
    }
    display_init(&cfg);
    touch_start(&cfg);
    status("move-display", "reading ssh key", NULL, NULL);
    int ssh = ssh_start_init(&cfg);
    const char *ap_pass = wlan_ap_password_load();
    display_forget_status();

    net_start(&cfg, ssh, ap_pass);
}
