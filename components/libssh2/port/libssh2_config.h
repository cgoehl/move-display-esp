/*
 * libssh2 build configuration for ESP-IDF (newlib + lwIP) and for the PC
 * test build (glibc), in place of the one CMake/autotools would generate.
 * Not part of upstream libssh2.
 */
#ifndef MD_LIBSSH2_CONFIG_H
#define MD_LIBSSH2_CONFIG_H

#define HAVE_UNISTD_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_SYS_SOCKET_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_ARPA_INET_H 1
#define HAVE_NETINET_IN_H 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_STRTOLL 1
#define HAVE_SNPRINTF 1
#define HAVE_SELECT 1
#define HAVE_O_NONBLOCK 1

/* Not needed for "log in with one key, run one command". */
#define LIBSSH2_NO_DSA 1
#define LIBSSH2_NO_3DES 1
#define LIBSSH2_NO_BLOWFISH 1
#define LIBSSH2_NO_RC4 1
#define LIBSSH2_NO_CAST 1
#define LIBSSH2_NO_HMAC_RIPEMD 1

#endif
