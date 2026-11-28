# The hardware-free core (../core) is built into main; it is also built and
# tested on the PC with core/Makefile.
idf_component_register(
    SRCS
        "app_main.c"
        "board.c"
        "display.c"
        "md_ssh_client.c"
        "net.c"
        "panel/esp_lcd_st7123.c"
        "ssh_start.c"
        "../core/md_cfg.c"
        "../core/md_receiver.c"
        "../core/md_render.c"
        "../core/md_ssh.c"
        "../core/md_sshstart.c"
        "../core/md_text.c"
    INCLUDE_DIRS "." "../core"
    REQUIRES
        driver
        esp_app_format
        esp_driver_i2c
        esp_driver_ledc
        esp_driver_sdspi
        esp_driver_spi
        esp_event
        esp_hw_support
        esp_lcd
        esp_netif
        esp_timer
        esp_wifi
        fatfs
        libssh2
        lwip
        mbedtls
        sdmmc
)
