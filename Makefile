# carside for QNX 8.0, with the SDP's qcc (after: source qnxsdp-env.sh).
#   make                      x86_64 (QEMU)
#   make TARGET=gcc_ntoaarch64le   (Raspberry Pi 4)
# Off QNX, use scripts/build.sh.
QCC ?= qcc
TARGET ?= gcc_ntox86_64
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter
OUT := build/qnx-$(TARGET)
CORE := $(wildcard src/*.c)
PROGRAMS := carbus carsided carside-act carsim carside-mcp carside carside-tests

all: $(addprefix $(OUT)/,$(PROGRAMS))

$(OUT):
	mkdir -p $@

$(OUT)/carbus: qnx/carbus.c qnx/qnxbus.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
$(OUT)/carsided: qnx/carsided.c qnx/qnxbus.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
$(OUT)/carside-act: qnx/carside_act.c qnx/qnxbus.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
$(OUT)/carsim: qnx/carsim_main.c qnx/qnxbus.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
$(OUT)/carside-mcp: qnx/carside_mcp.c qnx/qnxbus.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
# the one program, as off QNX, and the unit tests, to run on the target
$(OUT)/carside: tools/carside.c tools/serve.c $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm
$(OUT)/carside-tests: $(wildcard tests/*.c) $(CORE) | $(OUT)
	$(QCC) -V$(TARGET) -std=gnu11 $(CFLAGS) -o $@ $^ -lm

clean:
	rm -rf build/qnx-*

.PHONY: all clean
