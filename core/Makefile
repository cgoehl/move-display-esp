# PC build of the hardware-free core, for tests.
#   make test            unit tests (SAN=1: with sanitizers)
#   make interop         against the real daemon in ../../move-display
#   make check-protocol  protocol.h still identical to the daemon's

CC ?= cc
# SAN=1 adds ASan/UBSan (needs libasan/libubsan installed; CI sets it).
CFLAGS ?= -std=c11 -O1 -g -Wall -Wextra -Wpedantic -Wshadow -Werror
ifeq ($(SAN),1)
CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=all
endif
BUILD ?= build
MOVE_DISPLAY ?= ../../move-display

SRC = md_cfg.c md_receiver.c md_render.c md_text.c
HDR = $(wildcard *.h)

all: $(BUILD)/test_core $(BUILD)/pc_client

$(BUILD):
	mkdir -p $@

$(BUILD)/test_core: test_core.c $(SRC) $(HDR) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_core.c $(SRC)

$(BUILD)/pc_client: pc_client.c $(SRC) $(HDR) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ pc_client.c $(SRC)

test: $(BUILD)/test_core
	$(BUILD)/test_core ../move-display.cfg.example

interop: $(BUILD)/pc_client
	sh interop.sh $(BUILD)/pc_client $(MOVE_DISPLAY)/module/daemon $(abspath $(BUILD))

check-protocol:
	diff -u $(MOVE_DISPLAY)/module/daemon/protocol.h protocol.h && echo "protocol.h in sync"

clean:
	rm -rf $(BUILD)

.PHONY: all test interop check-protocol clean
