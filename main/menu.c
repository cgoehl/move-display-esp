#include "menu.h"

#include <stdio.h>
#include <string.h>

#include "display.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "md_text.h"
#include "wlan.h"

static const char *TAG = "menu";

#define LINES 5
#define MENU_IDLE_CLOSE_MS 30000

enum { EV_TOGGLE, EV_TAP };
struct ev {
    int type;
    float y;
};

static QueueHandle_t s_q;
static int s_open;
static TickType_t s_opened_at;

static void post(int type, float y)
{
    if (!s_q) {
        return;
    }
    struct ev e = {.type = type, .y = y};
    xQueueSend(s_q, &e, 0);
}

void menu_toggle(void)
{
    post(EV_TOGGLE, 0);
}

void menu_tap(float y)
{
    post(EV_TAP, y);
}

/* Line i of the screen; the current mode is marked with '*'. */
static void build(char lines[LINES][MD_TEXT_LINE_CHARS + 1], const char *ssid)
{
    enum wlan_mode m = wlan_mode();
    snprintf(lines[0], sizeof lines[0], "Wi-Fi mode");
    snprintf(lines[1], sizeof lines[1], "%cclient: %.12s", m == WLAN_CLIENT ? '*' : ' ', ssid);
    snprintf(lines[2], sizeof lines[2], "%cAP: same as home!", m == WLAN_AP_HOME ? '*' : ' ');
    snprintf(lines[3], sizeof lines[3], "%cAP: %s", m == WLAN_AP_OWN ? '*' : ' ', MD_WIFI_AP_SSID);
    if (wlan_has_own_ap()) {
        snprintf(lines[4], sizeof lines[4], "pw: %.17s", wlan_ap_password());
    } else {
        snprintf(lines[4], sizeof lines[4], "(no %s)", MD_WIFI_AP_PASS_FILE);
    }
}

int menu_service(void)
{
    if (!s_q) {
        s_q = xQueueCreate(4, sizeof(struct ev));
    }
    struct ev e;
    while (s_q && xQueueReceive(s_q, &e, 0) == pdTRUE) {
        if (e.type == EV_TOGGLE) {
            s_open = !s_open;
            s_opened_at = xTaskGetTickCount();
            ESP_LOGI(TAG, "%s", s_open ? "open" : "closed");
            if (!s_open) {
                display_forget_status();
            }
        } else if (e.type == EV_TAP && s_open) {
            /* Picture-relative y (1 top, -1 bottom) to a source row. */
            int row = (int)((1.0f - e.y) * 0.5f * 64.0f);
            int line = md_text_line_at(LINES, row);
            static const enum wlan_mode pick[LINES] = {0, WLAN_CLIENT, WLAN_AP_HOME, WLAN_AP_OWN, 0};
            if (line >= 1 && line <= 3) {
                ESP_LOGI(TAG, "line %d", line);
                wlan_request(pick[line]);
                s_open = 0;
                display_forget_status();
            }
        }
    }
    if (s_open && xTaskGetTickCount() - s_opened_at > pdMS_TO_TICKS(MENU_IDLE_CLOSE_MS)) {
        s_open = 0;
        display_forget_status();
    }
    if (!s_open) {
        return 0;
    }
    char buf[LINES][MD_TEXT_LINE_CHARS + 1];
    build(buf, wlan_ssid());
    const char *lines[LINES];
    for (int i = 0; i < LINES; i++) {
        lines[i] = buf[i];
    }
    display_status(lines, LINES);
    return 1;
}
