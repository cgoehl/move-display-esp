# libssh2 1.11.1 with its mbedTLS backend (ESP-IDF's mbedTLS). Only the
# sources a client session needs are vendored: no agent, SFTP, SCP,
# publickey subsystem or known-hosts API. See README.md.
idf_component_register(
    SRCS
        "src/bcrypt_pbkdf.c"
        "src/channel.c"
        "src/comp.c"
        "src/chacha.c"
        "src/cipher-chachapoly.c"
        "src/crypt.c"
        "src/crypto.c"
        "src/global.c"
        "src/hostkey.c"
        "src/keepalive.c"
        "src/kex.c"
        "src/mac.c"
        "src/misc.c"
        "src/packet.c"
        "src/pem.c"
        "src/poly1305.c"
        "src/session.c"
        "src/transport.c"
        "src/userauth.c"
        "src/userauth_kbd_packet.c"
        "src/version.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src" "port"
    REQUIRES mbedtls lwip
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE HAVE_CONFIG_H LIBSSH2_MBEDTLS)
# Upstream code; its warnings are not ours to fix.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function -Wno-unused-variable
    -Wno-unused-but-set-variable -Wno-sign-compare -Wno-maybe-uninitialized -Wno-format)
