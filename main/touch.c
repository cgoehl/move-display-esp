#include "touch.h"

#include "display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal.h"
#include "md_gesture.h"
#include "menu.h"

static const char *TAG = "touch";

#define POLL_MS 20

static void touch_task(void *arg)
{
    (void)arg;
    struct md_gesture g;
    md_gesture_init(&g, 0.0f); /* brightness swipes on the right half */
    int down_level = -1; /* brightness when the finger came down */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        float x = 0, y = 0;
        int pressed = hal_touch_read(&x, &y);
        int level = 0;
        uint64_t now = (uint64_t)(esp_timer_get_time() / 1000);
        switch (md_gesture_update(&g, pressed, x, y, now, display_brightness(), &level)) {
        case MD_G_TOUCH:
            ESP_LOGD(TAG, "down at (%.2f, %.2f)", (double)x, (double)y);
            down_level = display_brightness();
            display_wake();
            break;
        case MD_G_LEVEL:
            display_set_brightness(level);
            break;
        case MD_G_DOUBLE_TAP:
            /* Right half: backlight off/on. Left half: the Wi-Fi menu. */
            if (g.tap_x < 0.0f) {
                menu_toggle();
            } else {
                display_toggle_backlight();
            }
            break;
        case MD_G_TAP:
            menu_tap(g.tap_y);
            break;
        case MD_G_NONE:
            break;
        }
        /* One log line per swipe that changed something. */
        if (!pressed && down_level >= 0) {
            if (display_brightness() != down_level) {
                ESP_LOGI(TAG, "brightness %d", display_brightness());
            }
            down_level = -1;
        }
    }
}

void touch_start(const struct md_cfg *cfg)
{
    if (!hal_touch_init(cfg->rotation)) {
        ESP_LOGW(TAG, "no touch controller: no brightness gestures");
        return;
    }
    xTaskCreate(touch_task, "touch", 4096, NULL, 3, NULL);
}
