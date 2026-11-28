#include "ssh_start.h"

#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "md_ssh.h"
#include "md_ssh_client.h"

static const char *TAG = "ssh";

#define SSH_TIMEOUT_MS 10000
#define SSH_TASK_STACK 16384

static char s_pem[MD_SSHC_PEM_MAX];
static char s_pub[MD_SSH_LINE_MAX];
static struct md_hostkey s_expect; /* len 0: learn it on the first login */
static TaskHandle_t s_task;
static QueueHandle_t s_results;
static volatile uint32_t s_ip;

static const char *result_name(enum md_ss_result r)
{
    static const char *const names[] = {"started", "running", "stopped",         "daemon failed",
                                        "no answer", "auth",  "host key changed", "error"};
    return (unsigned)r < sizeof names / sizeof names[0] ? names[r] : "?";
}

/* Our key: read it, or make one on first boot. Returns 1 if usable. */
static int load_key(void)
{
    uint8_t q[MD_SSH_P256_POINT];
    int n = board_sd_read(MD_SSH_KEY_FILE, s_pem, sizeof s_pem - 1);
    if (n == -2) {
        ESP_LOGI(TAG, "no %s: creating a key pair", MD_SSH_KEY_FILE);
        if (md_sshc_keygen(s_pem, sizeof s_pem, q) != 0 || !md_ssh_pub_line(q, s_pub, sizeof s_pub)) {
            ESP_LOGE(TAG, "key generation failed");
            return 0;
        }
        /* Private key first: a .pub without its key would be useless. */
        int w = board_sd_write_new(MD_SSH_KEY_FILE, s_pem, strlen(s_pem));
        if (w != 0) {
            ESP_LOGE(TAG, "cannot write %s (%d): no ssh start", MD_SSH_KEY_FILE, w);
            return 0;
        }
        ESP_LOGI(TAG, "wrote %s", MD_SSH_KEY_FILE);
    } else if (n < 0) {
        ESP_LOGW(TAG, "cannot read %s (%d): no ssh start", MD_SSH_KEY_FILE, n);
        return 0;
    } else {
        s_pem[n] = '\0';
        if (md_sshc_key_point(s_pem, (size_t)n, q) != 0 || !md_ssh_pub_line(q, s_pub, sizeof s_pub)) {
            ESP_LOGW(TAG, "%s is not an ECDSA P-256 PEM key: no ssh start", MD_SSH_KEY_FILE);
            return 0;
        }
    }
    /* The .pub, if it is not there (first boot, or deleted). */
    int w = board_sd_write_new(MD_SSH_PUB_FILE, s_pub, strlen(s_pub));
    if (w == 0) {
        ESP_LOGI(TAG, "wrote %s: add it to the Move (README)", MD_SSH_PUB_FILE);
    } else if (w != -2) {
        ESP_LOGW(TAG, "cannot write %s (%d)", MD_SSH_PUB_FILE, w);
    }
    ESP_LOGI(TAG, "key: %.*s", (int)strcspn(s_pub, "\n"), s_pub);
    return 1;
}

static int load_host_key(const struct md_cfg *cfg)
{
    if (cfg->host_key.len) {
        s_expect = cfg->host_key;
        ESP_LOGI(TAG, "Move host key pinned by host_key");
        return 1;
    }
    char text[MD_SSH_LINE_MAX];
    int n = board_sd_read(MD_SSH_KNOWN_HOST_FILE, text, sizeof text);
    if (n == -2) {
        ESP_LOGI(TAG, "no %s yet: trusting the Move's key on first login", MD_SSH_KNOWN_HOST_FILE);
        return 1;
    }
    if (n < 0 || !md_hostkey_parse(text, (size_t)n, &s_expect)) {
        /* Never fall back to trusting anyone: the file is there for a reason. */
        ESP_LOGW(TAG, "%s unreadable: delete it to learn the key again", MD_SSH_KNOWN_HOST_FILE);
        return 0;
    }
    return 1;
}

static void ssh_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        struct md_sshc_req req = {
            .ip = s_ip,
            .port = MD_SSH_PORT,
            .user = MD_SSH_USER,
            .key_pem = s_pem,
            .pub_line = s_pub,
            .expect = &s_expect,
            .timeout_ms = SSH_TIMEOUT_MS,
        };
        struct md_hostkey seen;
        char why[160];
        int64_t t0 = esp_timer_get_time();
        enum md_ss_result r = md_sshc_start(&req, &seen, why, sizeof why);
        ESP_LOGI(TAG, "%s: %s (%d ms)", result_name(r), why, (int)((esp_timer_get_time() - t0) / 1000));

        /* Trust on first use, once the forced command ran. */
        if (!s_expect.len && md_ss_logged_in(r)) {
            char line[MD_SSH_LINE_MAX];
            s_expect = seen;
            if (md_hostkey_format(&seen, line, sizeof line)) {
                int w = board_sd_write_new(MD_SSH_KNOWN_HOST_FILE, line, strlen(line));
                ESP_LOGI(TAG, "Move host key %s: %.*s", w == 0 ? "stored" : "not stored", (int)strcspn(line, "\n"),
                         line);
            }
        }
        xQueueOverwrite(s_results, &r);
    }
}

int ssh_start_init(const struct md_cfg *cfg)
{
    if (!load_key() || !load_host_key(cfg)) {
        return 0;
    }
    s_results = xQueueCreate(1, sizeof(enum md_ss_result));
    if (!s_results || xTaskCreate(ssh_task, "ssh", SSH_TASK_STACK, NULL, 4, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the ssh task");
        return 0;
    }
    return 1;
}

void ssh_start_request(uint32_t ip)
{
    s_ip = ip;
    xTaskNotifyGive(s_task);
}

int ssh_start_take_result(enum md_ss_result *r)
{
    return s_results && xQueueReceive(s_results, r, 0) == pdTRUE;
}
