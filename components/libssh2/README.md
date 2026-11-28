# libssh2 (vendored)

[libssh2](https://libssh2.org) **1.11.1**, from the release tarball
`libssh2-1.11.1.tar.gz`
(<https://github.com/libssh2/libssh2/releases/tag/libssh2-1.11.1>,
SHA-256 `d9ec76cbe34db98eec3539fe2c899d26b0c837cb3eb466a56b0f109cabf658f7`).
BSD-3-Clause, see [COPYING](COPYING). The files under `src/` and `include/`
are unchanged except for one local patch (below).

Only what an ssh client session needs is here: `src/` without the other
crypto backends (OpenSSL, libgcrypt, WinCNG, OS/400), the agent, SFTP, SCP,
the publickey subsystem and the known-hosts API. `mbedtls.c` and
`blowfish.c` are not compiled on their own; `crypto.c` and
`bcrypt_pbkdf.c` include them.

## Local patch

`src/mbedtls.c`, `_libssh2_mbedtls_ecdsa_new_private_frommemory()`: the key
is copied into a buffer one byte longer than the data, and that last byte is
handed to `mbedtls_pk_parse_key()` without being set. mbedTLS parses PEM only
if the last byte is NUL, so loading an ECDSA key from memory failed or
worked depending on what the allocator left there ("Callback returned
error" on login, about every other time on a PC). The patch sets the byte to
0 (one line, marked `move-display-tab5`). Upstream has since rewritten this
code; drop the patch when moving to a release that has.

## Ours, not upstream

`CMakeLists.txt` (the ESP-IDF component) and
`port/libssh2_config.h` (what CMake would generate). The PC build of the
same sources is in `core/Makefile` (`make -C core ssh-interop`).

Used by `main/md_ssh_client.c` to start the daemon on the Move
(`docs/SSH_START.md`).
