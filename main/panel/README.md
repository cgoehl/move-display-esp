# Vendored panel code

From M5Stack's [M5Tab5-UserDemo](https://github.com/m5stack/M5Tab5-UserDemo),
`platforms/tab5/components/m5stack_tab5` (the Tab5 BSP), Apache-2.0
(`LICENSE`):

| File | Source | Changes |
|---|---|---|
| `esp_lcd_st7123.c`, `esp_lcd_st7123.h` | `esp_lcd_st7123.c`, `priv_include/esp_lcd_st7123.h` (© Espressif) | none |
| `st7123_init.h` | `st7123_vendor_specific_init_default` in `m5stack_tab5.c` | wrapped in a header |
| `ili9881c_init.h` | `include/bsp/ili9881_init_data.c` | wrapped in a header |

The ILI9881C driver itself is the registry component
`espressif/esp_lcd_ili9881c` 1.0.1. The DSI timings in `../board.c` are the
BSP's.
