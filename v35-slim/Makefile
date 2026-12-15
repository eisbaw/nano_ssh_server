# The default is portable C99 with POSIX sockets. The optional size
# benchmark reuses the v33 Linux adapter and needs GCC with x32 support.
CC ?= cc
PORT ?= 2222
PYTHON ?= python3
SIZE ?= size
CFLAGS ?= -Os
WARN = -Wall -Wextra -Werror
STRICT = -std=c99 -pedantic $(WARN)
TARGET = nano_ssh_server
CORE = nanossh.c nanossh.h
ADAPTER = ../v33-portable
IMAGE = benchmark/$(TARGET)
POSIX_SMALL = posix-small/$(TARGET)

.PHONY: all clean compare benchmark test test-benchmark sanitize posix-small test-posix-small
all: $(TARGET)

$(TARGET): $(CORE) net_posix.c Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT) -D_POSIX_C_SOURCE=200809L \
		-DPORT=$(PORT) nanossh.c net_posix.c $(LDFLAGS) -lm -o $@

# Same two C99 sources with GNU ELF size options. Keep RELRO and
# separate executable and writable segments. No assembly adapter.
posix-small: $(POSIX_SMALL)
	wc -c $(POSIX_SMALL)

$(POSIX_SMALL): $(CORE) net_posix.c Makefile
	mkdir -p posix-small
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT) -D_POSIX_C_SOURCE=200809L \
		-DPORT=$(PORT) -Oz -flto -fno-math-errno -fno-plt \
		-fno-asynchronous-unwind-tables nanossh.c net_posix.c $(LDFLAGS) \
		-Wl,-z,noseparate-code,-z,now,-z,relro,-z,nosectionheader -lm -o $@

# Reproduce the portable object comparison with v34's compiler flags.
CORE_FLAGS = -Oz -fno-unwind-tables -fno-asynchronous-unwind-tables \
	-fdata-sections -ffunction-sections -fno-pie \
	-fno-inline-functions-called-once -fno-move-loop-invariants \
	-fno-caller-saves -fno-tree-reassoc -fno-ssa-phiopt \
	-fira-region=all -fno-tree-ccp -fno-gcse -fno-cse-follow-jumps

compare:
	$(CC) $(CPPFLAGS) $(STRICT) $(CORE_FLAGS) -c ../v34-compact/nanossh.c -o v34.o
	$(CC) $(CPPFLAGS) $(STRICT) $(CORE_FLAGS) -c nanossh.c -o v35.o
	$(SIZE) v34.o v35.o

# No x32 libraries or x32 kernel support needed. Pointers inside the
# program are 32-bit, the ELF header and system calls are x86-64.
SMALL = -Oz -flto -ffunction-sections -fdata-sections -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -fno-stack-protector -fno-ident \
	-fomit-frame-pointer -fvisibility=hidden -fno-plt -fno-common \
	-fcf-protection=none -fno-pie -fzero-call-used-regs=skip \
	-fno-inline-functions-called-once -fno-move-loop-invariants \
	-mtune=core2 -fno-tree-reassoc -fno-ssa-phiopt \
	-fno-tree-ccp -fno-stack-clash-protection -fno-math-errno \
	-mx32 -mpreferred-stack-boundary=3 -maddress-mode=long -mno-red-zone \
	-fno-tree-scev-cprop -fno-tree-dominator-opts -fno-tree-loop-ivcanon \
	-fno-tree-ter -fno-caller-saves -fno-forward-propagate \
	-fno-code-hoisting -fno-gcse -fno-shrink-wrap -ffixed-r11 \
	-Iinc -I$(ADAPTER) -DPORT=$(PORT) -DNANOSSH_ENTER=nanossh_restart \
	-DNANOSSH_CONFIG_FILE='"net_linux_x86_64.h"' -nostdlib -static

benchmark: $(IMAGE)
	wc -c $(IMAGE)

$(IMAGE): $(CORE) $(ADAPTER)/net_linux_x86_64.c $(ADAPTER)/net_linux_x86_64.h \
	$(ADAPTER)/nanossh.h inc/math.h inc/string.h inc/stdint.h tiny.ld Makefile
	mkdir -p benchmark
	$(CC) $(STRICT) $(SMALL) -c nanossh.c -o benchmark/core.o
	$(CC) -std=gnu99 $(WARN) $(SMALL) -c $(ADAPTER)/net_linux_x86_64.c -o benchmark/net.o
	$(CC) $(SMALL) benchmark/core.o benchmark/net.o -o $@.elf \
		-Wl,--gc-sections,--build-id=none,-z,norelro,--no-eh-frame-hdr \
		-Wl,-T,tiny.ld,--defsym=PORT=$(PORT)
	objcopy -O binary $@.elf $@
	chmod +x $@

test: $(TARGET)
	cd .. && bash tests/run_all.sh v35-slim
	$(PYTHON) ../tests/test_probes.py v35-slim
	$(PYTHON) ../tests/test_portable.py --version v35-slim

test-posix-small: posix-small
	cd .. && bash tests/run_all.sh "$(CURDIR)/posix-small"
	$(PYTHON) ../tests/test_probes.py v35-slim --binary $(POSIX_SMALL)

test-benchmark: benchmark
	cd .. && bash tests/run_all.sh "$(CURDIR)/benchmark"
	$(PYTHON) ../tests/test_probes.py v35-slim --binary $(IMAGE)

sanitize:
	$(PYTHON) ../tests/test_portable.py --version v35-slim --sanitize

clean:
	rm -f v34.o v35.o $(TARGET) $(POSIX_SMALL) $(IMAGE) $(IMAGE).elf benchmark/core.o benchmark/net.o
