# The M5Stack Tab5 behind hal.h. Pinned dependencies: idf_component.yml.
idf_component_register(
    SRCS
        "board.c"
        "hal_tab5.c"
        "panel/esp_lcd_st7123.c"
    INCLUDE_DIRS "."
    REQUIRES
        core
        md_hal
    PRIV_REQUIRES
        driver
        esp_driver_i2c
        esp_driver_ledc
        esp_driver_sdspi
        esp_driver_spi
        esp_hw_support
        esp_lcd
        espressif__esp_lcd_touch_gt911
        espressif__esp_lcd_touch_st7123
        fatfs
        sdmmc
)
