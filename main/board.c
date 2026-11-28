/*
 * Tab5 bring-up. Pins, addresses, IO-expander bits and DSI timings are the
 * M5Stack BSP's (M5Tab5-UserDemo, components/m5stack_tab5); the SD card's
 * SPI pins are Launcher's (boards/m5stack-tab5). See docs/CONCEPT.md.
 */
#include "board.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "esp_lcd_ili9881c.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_lcd_touch_st7123.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

#include "panel/esp_lcd_st7123.h"
#include "panel/ili9881c_init.h"
#include "panel/st7123_init.h"

static const char *TAG = "board";

/* ---- I2C and IO expanders (PI4IOE5V6408) ---------------------------------- */

#define I2C_SDA 31
#define I2C_SCL 32
#define EXP1_ADDR 0x43
#define EXP2_ADDR 0x44
#define EXP_REG_IO_DIR 0x03
#define EXP_REG_OUT_SET 0x05
#define EXP_REG_OUT_H_IM 0x07
#define EXP_REG_IN_DEF_STA 0x09
#define EXP_REG_PULL_EN 0x0b
#define EXP_REG_PULL_SEL 0x0d
#define EXP_REG_INT_MASK 0x11

static i2c_master_bus_handle_t s_i2c;

static void exp_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = {reg, val};
    esp_err_t err = i2c_master_transmit(dev, b, sizeof b, 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "io expander reg 0x%02x: %s", reg, esp_err_to_name(err));
    }
}

static esp_err_t exp_add(uint8_t addr, i2c_master_dev_handle_t *dev)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(s_i2c, &cfg, dev);
}

/*
 * Frees the bus before the driver takes it. A reset of the P4 alone (from
 * Launcher, or the USB reset) leaves the devices on the bus running; one may
 * still hold SDA low in the middle of a byte. Up to 9 clocks let it finish;
 * a STOP ends the transfer.
 */
static void i2c_bus_recover(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ull << I2C_SDA) | (1ull << I2C_SCL),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);
    gpio_set_level(I2C_SCL, 1);
    gpio_set_level(I2C_SDA, 1);
    esp_rom_delay_us(10);
    int sda = gpio_get_level(I2C_SDA), scl = gpio_get_level(I2C_SCL);
    int clocks = 0;
    while (!gpio_get_level(I2C_SDA) && clocks < 9) {
        gpio_set_level(I2C_SCL, 0);
        esp_rom_delay_us(5);
        gpio_set_level(I2C_SCL, 1);
        esp_rom_delay_us(5);
        clocks++;
    }
    /* STOP: SDA rises while SCL is high. */
    gpio_set_level(I2C_SDA, 0);
    esp_rom_delay_us(5);
    gpio_set_level(I2C_SCL, 1);
    esp_rom_delay_us(5);
    gpio_set_level(I2C_SDA, 1);
    esp_rom_delay_us(5);
    if (!sda || !scl) {
        ESP_LOGW(TAG, "i2c: bus was held (SDA %d, SCL %d), %d clocks, now SDA %d SCL %d", sda, scl, clocks,
                 gpio_get_level(I2C_SDA), gpio_get_level(I2C_SCL));
    }
}

esp_err_t board_init(void)
{
    i2c_bus_recover();
    i2c_master_bus_config_t bus = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .sda_io_num = I2C_SDA,
        .scl_io_num = I2C_SCL,
        .i2c_port = 0,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &s_i2c), TAG, "i2c bus");

    i2c_master_dev_handle_t e1, e2;
    ESP_RETURN_ON_ERROR(exp_add(EXP1_ADDR, &e1), TAG, "io expander 1");
    ESP_RETURN_ON_ERROR(exp_add(EXP2_ADDR, &e2), TAG, "io expander 2");

    /* No software reset (register 0x01): the expander resets while the write
     * is still on the bus and NACKs it, and after that NACK ESP-IDF 5.4.1
     * may wait for "bus idle" forever (a black screen at boot, seen on a
     * Tab5). Every register used is written below instead. */

    /* Expander 1: P1 speaker, P2 ext 5 V, P4 LCD reset, P5 touch reset,
     * P6 camera reset. As the BSP, but the speaker amplifier stays off.
     * LCD and touch get a real reset pulse (low, then high): started from
     * Launcher they are still running in whatever state it left. */
    exp_write(e1, EXP_REG_OUT_SET, 0x44);  /* P2 P6 high; P4, P5 low: LCD and touch in reset */
    exp_write(e1, EXP_REG_IO_DIR, 0x7f);   /* P0..P6 outputs */
    exp_write(e1, EXP_REG_OUT_H_IM, 0x00);
    exp_write(e1, EXP_REG_PULL_SEL, 0x7f);
    exp_write(e1, EXP_REG_PULL_EN, 0x7f);
    vTaskDelay(pdMS_TO_TICKS(20));
    exp_write(e1, EXP_REG_OUT_SET, 0x74);  /* P2 P4 P5 P6 high (BSP: 0x76, +P1 speaker) */

    /* Expander 2: P0 Wi-Fi (C6) power, P3 USB 5 V, P7 charging. As the BSP. */
    exp_write(e2, EXP_REG_IO_DIR, 0xb9);
    exp_write(e2, EXP_REG_OUT_H_IM, 0x06);
    exp_write(e2, EXP_REG_PULL_SEL, 0xb9);
    exp_write(e2, EXP_REG_PULL_EN, 0xf9);
    exp_write(e2, EXP_REG_IN_DEF_STA, 0x40);
    exp_write(e2, EXP_REG_INT_MASK, 0xbf);
    exp_write(e2, EXP_REG_OUT_SET, 0x09);  /* P0 Wi-Fi power, P3 USB 5 V */

    vTaskDelay(pdMS_TO_TICKS(100)); /* panel and touch out of reset; GT911 needs ~50 ms */
    return ESP_OK;
}

/* ---- Backlight -------------------------------------------------------------- */

#define BACKLIGHT_GPIO 22
#define BACKLIGHT_CH LEDC_CHANNEL_1
#define BACKLIGHT_MAX 4095 /* 12 bit */

esp_err_t board_backlight_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_12_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), TAG, "backlight timer");
    ledc_channel_config_t c = {
        .gpio_num = BACKLIGHT_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = BACKLIGHT_CH,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    return ledc_channel_config(&c);
}

void board_backlight_set(int permyriad)
{
    permyriad = permyriad < 0 ? 0 : permyriad > 10000 ? 10000 : permyriad;
    /* Rounded, but never 0 unless asked: the lowest levels are a few counts. */
    uint32_t duty = (uint32_t)((BACKLIGHT_MAX * permyriad + 5000) / 10000);
    if (permyriad > 0 && duty == 0) {
        duty = 1;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, BACKLIGHT_CH, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, BACKLIGHT_CH);
}

/* ---- Panel -------------------------------------------------------------------- */

#define PANEL_W 720
#define PANEL_H 1280
#define DSI_PHY_LDO_CHAN 3
#define DSI_PHY_LDO_MV 2500
#define GT911_ADDR 0x5d
#define GT911_ADDR_BACKUP 0x14
#define ST7123_TOUCH_ADDR 0x55
#define TOUCH_INT_GPIO 23 /* GT911 INT (M5 BSP) */

static uint8_t s_touch_addr; /* the touch controller found, 0 if none */

static SemaphoreHandle_t s_refresh;
static int s_swap_pending;

static bool IRAM_ATTR on_refresh_done(esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t *edata,
                                      void *ctx)
{
    (void)panel;
    (void)edata;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)ctx, &woken);
    return woken == pdTRUE;
}

static esp_err_t dsi_bus(int lane_mbps, esp_lcd_dsi_bus_handle_t *bus, esp_lcd_panel_io_handle_t *io)
{
    static esp_ldo_channel_handle_t phy_ldo;
    if (!phy_ldo) {
        esp_ldo_channel_config_t ldo = {.chan_id = DSI_PHY_LDO_CHAN, .voltage_mv = DSI_PHY_LDO_MV};
        ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo, &phy_ldo), TAG, "DSI PHY LDO");
    }
    esp_lcd_dsi_bus_config_t bc = {
        .bus_id = 0,
        .num_data_lanes = 2,
        .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,
        .lane_bit_rate_mbps = lane_mbps,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bc, bus), TAG, "DSI bus");
    esp_lcd_dbi_io_config_t dbi = {.virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8};
    return esp_lcd_new_panel_io_dbi(*bus, &dbi, io);
}

static esp_err_t panel_ili9881c(esp_lcd_panel_handle_t *panel)
{
    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(dsi_bus(730, &bus, &io), TAG, "ILI9881C DSI");
    esp_lcd_dpi_panel_config_t dpi = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = 60,
        .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,
        .num_fbs = 2,
        .video_timing = {
            .h_size = PANEL_W,
            .v_size = PANEL_H,
            .hsync_back_porch = 140,
            .hsync_pulse_width = 40,
            .hsync_front_porch = 40,
            .vsync_back_porch = 20,
            .vsync_pulse_width = 4,
            .vsync_front_porch = 20,
        },
    };
    ili9881c_vendor_config_t vendor = {
        .init_cmds = tab5_lcd_ili9881c_specific_init_code_default,
        .init_cmds_size = sizeof tab5_lcd_ili9881c_specific_init_code_default /
                          sizeof tab5_lcd_ili9881c_specific_init_code_default[0],
        .mipi_config = {.dsi_bus = bus, .dpi_config = &dpi, .lane_num = 2},
    };
    esp_lcd_panel_dev_config_t dev = {
        .bits_per_pixel = 16,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .reset_gpio_num = -1,
        .vendor_config = &vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ili9881c(io, &dev, panel), TAG, "ILI9881C panel");
    return ESP_OK;
}

static esp_err_t panel_st7123(esp_lcd_panel_handle_t *panel)
{
    esp_lcd_dsi_bus_handle_t bus;
    esp_lcd_panel_io_handle_t io;
    ESP_RETURN_ON_ERROR(dsi_bus(965, &bus, &io), TAG, "ST7123 DSI");
    esp_lcd_dpi_panel_config_t dpi = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = 70,
        .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,
        .num_fbs = 2,
        .video_timing = {
            .h_size = PANEL_W,
            .v_size = PANEL_H,
            .hsync_pulse_width = 2,
            .hsync_back_porch = 40,
            .hsync_front_porch = 40,
            .vsync_pulse_width = 2,
            .vsync_back_porch = 8,
            .vsync_front_porch = 220,
        },
    };
    st7123_vendor_config_t vendor = {
        .init_cmds = st7123_vendor_specific_init_default,
        .init_cmds_size = sizeof st7123_vendor_specific_init_default / sizeof st7123_vendor_specific_init_default[0],
        .mipi_config = {.dsi_bus = bus, .dpi_config = &dpi, .lane_num = 2},
    };
    /* bits_per_pixel 24 with an RGB565 DPI stream is what the BSP does. */
    esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = -1,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_LITTLE,
        .bits_per_pixel = 24,
        .vendor_config = &vendor,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7123(io, &dev, panel), TAG, "ST7123 panel");
    return ESP_OK;
}

esp_err_t board_panel_init(board_panel_t *out)
{
    memset(out, 0, sizeof *out);
    /* The panel variant goes with its touch controller (as the BSP detects it). */
    if (i2c_master_probe(s_i2c, GT911_ADDR_BACKUP, 50) == ESP_OK) {
        s_touch_addr = GT911_ADDR_BACKUP;
    } else if (i2c_master_probe(s_i2c, GT911_ADDR, 50) == ESP_OK) {
        s_touch_addr = GT911_ADDR;
    } else if (i2c_master_probe(s_i2c, ST7123_TOUCH_ADDR, 50) == ESP_OK) {
        s_touch_addr = ST7123_TOUCH_ADDR;
    }
    int st7123 = s_touch_addr == ST7123_TOUCH_ADDR;
    out->name = st7123 ? "ST7123" : "ILI9881C";
    ESP_LOGI(TAG, "panel: %s", out->name);

    ESP_RETURN_ON_ERROR(st7123 ? panel_st7123(&out->panel) : panel_ili9881c(&out->panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(out->panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(out->panel), TAG, "panel init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(out->panel, true), TAG, "panel on");

    void *fb0, *fb1;
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(out->panel, 2, &fb0, &fb1), TAG, "framebuffers");
    out->fb[0] = fb0;
    out->fb[1] = fb1;

    s_refresh = xSemaphoreCreateBinary();
    esp_lcd_dpi_panel_event_callbacks_t cbs = {.on_refresh_done = on_refresh_done};
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_register_event_callbacks(out->panel, &cbs, s_refresh), TAG, "callbacks");
    return ESP_OK;
}

/* Waits until the buffer that is not shown can be drawn into. */
static void wait_swap(void)
{
    if (s_swap_pending) {
        /* The driver switches buffers at the end of a refresh; after that
         * refresh the old buffer is no longer scanned. 100 ms: a stalled
         * panel must not stall the mirror. */
        xSemaphoreTake(s_refresh, pdMS_TO_TICKS(100));
        s_swap_pending = 0;
    }
}

void board_panel_show(board_panel_t *p, int i)
{
    wait_swap();
    /* A buffer of the driver's own: no copy, just the cache write-back and
     * the switch at the next refresh. */
    esp_lcd_panel_draw_bitmap(p->panel, 0, 0, PANEL_W, PANEL_H, p->fb[i]);
    xSemaphoreTake(s_refresh, 0); /* a refresh that ended before the switch does not count */
    s_swap_pending = 1;
}

void board_panel_wait_back(void)
{
    wait_swap();
}

/* ---- Touch ----------------------------------------------------------------------- */

/* As M5Stack's BSP: panel resolution, no swap or mirror, polled (no INT). */
esp_err_t board_touch_init(esp_lcd_touch_handle_t *out)
{
    *out = NULL;
    if (!s_touch_addr) {
        return ESP_ERR_NOT_FOUND;
    }
    const esp_lcd_touch_config_t cfg = {
        .x_max = PANEL_W,
        .y_max = PANEL_H,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
    };
    esp_lcd_panel_io_handle_t io = NULL;
    if (s_touch_addr != ST7123_TOUCH_ADDR) {
        /* Wake the GT911 the way M5GFX does on every start (INT low 58 ms,
         * high 2 ms, then input): Launcher leaves it asleep, and asleep it
         * still answers I2C, with an empty config and no touches. */
        gpio_config_t io_int = {.pin_bit_mask = 1ull << TOUCH_INT_GPIO, .mode = GPIO_MODE_OUTPUT};
        gpio_config(&io_int);
        gpio_set_level(TOUCH_INT_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(58));
        gpio_set_level(TOUCH_INT_GPIO, 1);
        vTaskDelay(pdMS_TO_TICKS(2));
        io_int.mode = GPIO_MODE_INPUT;
        io_int.pull_up_en = GPIO_PULLUP_ENABLE;
        gpio_config(&io_int);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s_touch_addr == ST7123_TOUCH_ADDR) {
        esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_ST7123_CONFIG();
        io_cfg.scl_speed_hz = 100000;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c, &io_cfg, &io), TAG, "touch io");
        ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_st7123(io, &cfg, out), TAG, "ST7123 touch");
    } else {
        esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
        io_cfg.dev_addr = s_touch_addr;
        io_cfg.scl_speed_hz = 400000;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c, &io_cfg, &io), TAG, "touch io");
        ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_gt911(io, &cfg, out), TAG, "GT911 touch");
    }
    ESP_LOGI(TAG, "touch: %s at 0x%02x", s_touch_addr == ST7123_TOUCH_ADDR ? "ST7123" : "GT911", s_touch_addr);
    return ESP_OK;
}

/* ---- SD card (SPI mode) -------------------------------------------------------- */

#define SD_CS 42
#define SD_SCK 43
#define SD_MISO 39
#define SD_MOSI 44
#define SD_IO_LDO_CHAN 4
#define SD_IO_LDO_MV 3300
#define SD_MOUNT "/sd"

/* Mounts the card (SPI mode); released again by sd_unmount. */
static sdmmc_card_t *sd_mount(void)
{
    static esp_ldo_channel_handle_t io_ldo;
    if (!io_ldo) {
        esp_ldo_channel_config_t ldo = {.chan_id = SD_IO_LDO_CHAN, .voltage_mv = SD_IO_LDO_MV};
        if (esp_ldo_acquire_channel(&ldo, &io_ldo) != ESP_OK) {
            ESP_LOGW(TAG, "SD IO LDO not acquired; trying anyway");
        }
    }
    spi_bus_config_t bus = {
        .mosi_io_num = SD_MOSI,
        .miso_io_num = SD_MISO,
        .sclk_io_num = SD_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4000,
    };
    if (spi_bus_initialize(SPI2_HOST, &bus, SDSPI_DEFAULT_DMA) != ESP_OK) {
        return NULL;
    }
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.gpio_cs = SD_CS;
    dev.host_id = SPI2_HOST;
    esp_vfs_fat_mount_config_t mount = {
        .format_if_mount_failed = false, /* never touch someone else's card */
        .max_files = 1,
        .allocation_unit_size = 0,
    };
    sdmmc_card_t *card = NULL;
    esp_err_t err = esp_vfs_fat_sdspi_mount(SD_MOUNT, &host, &dev, &mount, &card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD mount: %s", esp_err_to_name(err));
        spi_bus_free(SPI2_HOST);
        return NULL;
    }
    return card;
}

static void sd_unmount(sdmmc_card_t *card)
{
    esp_vfs_fat_sdcard_unmount(SD_MOUNT, card);
    spi_bus_free(SPI2_HOST);
}

int board_sd_read(const char *name, char *buf, size_t cap)
{
    sdmmc_card_t *card = sd_mount();
    if (!card) {
        return -1;
    }
    int ret;
    char path[96];
    snprintf(path, sizeof path, SD_MOUNT "/%s", name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        ret = -2;
    } else {
        size_t n = fread(buf, 1, cap, f);
        int more = fgetc(f) != EOF;
        ret = ferror(f) || more ? -3 : (int)n;
        fclose(f);
    }
    sd_unmount(card);
    return ret;
}

int board_sd_write_new(const char *name, const void *data, size_t len)
{
    sdmmc_card_t *card = sd_mount();
    if (!card) {
        return -1;
    }
    char path[96];
    snprintf(path, sizeof path, SD_MOUNT "/%s", name);
    int ret = 0;
    /* O_EXCL: an existing file is never replaced. */
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        ret = errno == EEXIST ? -2 : -3;
    } else {
        ssize_t w = write(fd, data, len);
        if (fsync(fd) != 0 || w != (ssize_t)len) {
            ret = -3;
        }
        if (close(fd) != 0) {
            ret = -3;
        }
        if (ret) {
            unlink(path); /* no half-written key file */
        }
    }
    sd_unmount(card);
    return ret;
}
