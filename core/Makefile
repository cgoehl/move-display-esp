# PC build of the hardware-free core, for tests.
#   make test            unit tests (SAN=1: with sanitizers)
#   make interop         against the real daemon in ../../move-display-module
#   make check-protocol  protocol.h still identical to the daemon's
#   make ssh-interop     main/md_ssh_client.c against a local sshd and the
#                        daemon (downloads mbedTLS once; needs sshd)

CC ?= cc
# SAN=1 adds ASan/UBSan (needs libasan/libubsan installed; CI sets it).
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Wpedantic -Wshadow -Werror
ifeq ($(SAN),1)
CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=all
endif
BUILD ?= build
MODULE ?= ../../move-display-module

SRC = md_cfg.c md_gesture.c md_light.c md_receiver.c md_render.c md_ssh.c md_sshstart.c md_text.c md_wifi.c
HDR = $(wildcard *.h)

all: $(BUILD)/test_core $(BUILD)/pc_client

$(BUILD):
	mkdir -p $@

$(BUILD)/test_core: test_core.c $(SRC) $(HDR) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_core.c $(SRC) -lm

$(BUILD)/pc_client: pc_client.c $(SRC) $(HDR) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ pc_client.c $(SRC) -lm

test: $(BUILD)/test_core
	$(BUILD)/test_core ../move-display.cfg.example

interop: $(BUILD)/pc_client
	sh interop.sh $(BUILD)/pc_client $(MODULE)/daemon $(abspath $(BUILD))

# ---- ssh: the firmware's libssh2 + mbedTLS client, built for the PC ----------
# mbedTLS: the version ESP-IDF v5.4.1 ships, from the release tarball.
MBEDTLS_VER = 3.6.2
MBEDTLS_SHA256 = 8b54fb9bcf4d5a7078028e0520acddefb7900b3e66fec7f7175bb5b7d85ccdca
MBEDTLS = $(BUILD)/mbedtls-$(MBEDTLS_VER)
LIBSSH2 = ../components/libssh2
LIBSSH2_SRC = $(filter-out %/blowfish.c %/mbedtls.c,$(wildcard $(LIBSSH2)/src/*.c))
LIBSSH2_OBJ = $(patsubst $(LIBSSH2)/src/%.c,$(BUILD)/libssh2/%.o,$(LIBSSH2_SRC))
SSH_INC = -I. -I../main -I$(LIBSSH2)/include -I$(MBEDTLS)/include

$(MBEDTLS)/library/libmbedcrypto.a: | $(BUILD)
	curl -fsSL -o $(BUILD)/mbedtls.tar.bz2 \
	    https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$(MBEDTLS_VER)/mbedtls-$(MBEDTLS_VER).tar.bz2
	echo "$(MBEDTLS_SHA256)  $(BUILD)/mbedtls.tar.bz2" | sha256sum -c -
	tar -C $(BUILD) -xjf $(BUILD)/mbedtls.tar.bz2
	$(MAKE) -C $(MBEDTLS)/library CFLAGS=-O2 libmbedcrypto.a

# Upstream code: its own flags, no -Werror.
# Every source and header: crypto.c includes mbedtls.c.
$(BUILD)/libssh2/%.o: $(LIBSSH2)/src/%.c $(wildcard $(LIBSSH2)/src/*) $(wildcard $(LIBSSH2)/port/*) \
                      $(MBEDTLS)/library/libmbedcrypto.a
	@mkdir -p $(dir $@)
	$(CC) -O1 -g -w -DHAVE_CONFIG_H -DLIBSSH2_MBEDTLS -I$(LIBSSH2)/src -I$(LIBSSH2)/port $(SSH_INC) -c -o $@ $<

$(BUILD)/pc_ssh: pc_ssh.c ../main/md_ssh_client.c ../main/md_ssh_client.h md_ssh.c md_sshstart.c $(HDR) $(LIBSSH2_OBJ)
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE $(SSH_INC) -o $@ pc_ssh.c ../main/md_ssh_client.c md_ssh.c md_sshstart.c \
	    $(LIBSSH2_OBJ) $(MBEDTLS)/library/libmbedcrypto.a

ssh-interop: $(BUILD)/pc_ssh $(BUILD)/pc_client
	sh ssh_interop.sh $(BUILD)/pc_ssh $(BUILD)/pc_client $(MODULE)/daemon $(abspath $(BUILD))

check-protocol:
	diff -u $(MODULE)/daemon/protocol.h protocol.h && echo "protocol.h in sync"

clean:
	rm -rf $(BUILD)

.PHONY: all test interop ssh-interop check-protocol clean
