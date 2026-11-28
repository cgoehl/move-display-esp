# The hardware-free core as an ESP-IDF component (it is also built and
# tested on the PC with Makefile, which ignores this file).
idf_component_register(
    SRCS
        "md_cfg.c"
        "md_gesture.c"
        "md_light.c"
        "md_receiver.c"
        "md_render.c"
        "md_ssh.c"
        "md_sshstart.c"
        "md_text.c"
        "md_wifi.c"
    INCLUDE_DIRS "."
)
