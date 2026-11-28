# The board-independent app. The board is the component "board" from
# boards/<BOARD>/board (hal.h); core/ and components/ are the rest.
idf_component_register(
    SRCS
        "app_main.c"
        "display.c"
        "md_ssh_client.c"
        "menu.c"
        "net.c"
        "ssh_start.c"
        "touch.c"
        "wlan.c"
    INCLUDE_DIRS "."
    REQUIRES
        board
        core
        esp_app_format
        esp_event
        esp_netif
        esp_timer
        esp_wifi
        md_hal
        libssh2
        lwip
        mbedtls
)
