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
POSIX = ../v35-slim/net_posix.c
IMAGE = benchmark/$(TARGET)
POSIX_SMALL = posix-small/$(TARGET)

.PHONY: all clean compare mcu-size benchmark test test-benchmark sanitize posix-small test-posix-small cross valgrind
all: $(TARGET)

# No libm: the core needs no square root.
$(TARGET): $(CORE) $(POSIX) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT) -D_POSIX_C_SOURCE=200809L \
		-DPORT=$(PORT) nanossh.c $(POSIX) $(LDFLAGS) -o $@

# Same two C99 sources with GNU ELF size options. Keep RELRO and
# separate executable and writable segments. No assembly adapter.
posix-small: $(POSIX_SMALL)
	wc -c $(POSIX_SMALL)

$(POSIX_SMALL): $(CORE) $(POSIX) Makefile
	mkdir -p posix-small
	$(CC) $(CPPFLAGS) $(CFLAGS) $(STRICT) -D_POSIX_C_SOURCE=200809L \
		-DPORT=$(PORT) -Oz -flto -fno-math-errno -fno-plt \
		-fno-asynchronous-unwind-tables nanossh.c $(POSIX) $(LDFLAGS) \
		-Wl,-z,noseparate-code,-z,now,-z,relro,-z,nosectionheader -o $@

# Portable core sizes with v35's and v36's compiler flags. Distribution
# compilers that harden by default need the NOHARDEN options to match
# the published numbers; GCC 14.2 without hardening gives them as is.
CORE_FLAGS = -Oz -fno-unwind-tables -fno-asynchronous-unwind-tables \
	-fdata-sections -ffunction-sections -fno-pie \
	-fno-inline-functions-called-once -fno-move-loop-invariants \
	-fno-caller-saves -fno-tree-reassoc -fno-ssa-phiopt \
	-fira-region=all -fno-tree-ccp -fno-gcse -fno-cse-follow-jumps
NOHARDEN = -fcf-protection=none -fno-stack-protector \
	-fno-stack-clash-protection -U_FORTIFY_SOURCE

compare:
	$(CC) $(CPPFLAGS) $(STRICT) $(CORE_FLAGS) $(NOHARDEN) -c ../v36-lean/nanossh.c -o v36.o
	$(CC) $(CPPFLAGS) -DNANOSSH_BUFFERED_MAX=1400 $(STRICT) $(CORE_FLAGS) $(NOHARDEN) -c ../v36-lean/nanossh.c -o low.o
	$(CC) $(CPPFLAGS) $(STRICT) $(CORE_FLAGS) $(NOHARDEN) -c nanossh.c -o v37.o
	$(SIZE) v36.o low.o v37.o

# What the core costs in a linked Cortex-M image, C library and compiler
# runtime included, next to v35 and v36. Needs arm-none-eabi-gcc with
# newlib-nano (nix-shell mcu.nix).
mcu-size:
	bash mcu_size.sh

# Optional Linux x86-64 size benchmark: v33's assembly adapter, v35's x32
# data model, one RWX segment. No x32 libraries or kernel support needed.
# The optimization flags are v36's after a size sweep on v37's source;
# the benchmark tests below are what admitted them.
SMALL = -Oz -flto -ffunction-sections -fdata-sections -fno-unwind-tables \
	-fno-asynchronous-unwind-tables -fno-stack-protector -fno-ident \
	-fomit-frame-pointer -fvisibility=hidden -fno-plt -fno-common \
	-fcf-protection=none -fno-pie -fzero-call-used-regs=skip \
	-fno-stack-clash-protection -fno-math-errno \
	-fno-move-loop-invariants -mtune=core2 -fno-tree-reassoc -fno-ssa-phiopt \
	-fno-tree-ccp -fno-tree-scev-cprop -fno-tree-loop-ivcanon -fno-tree-ter \
	-fno-forward-propagate -fno-gcse -fno-shrink-wrap -fno-tree-vrp \
	-fno-if-conversion -fno-cse-follow-jumps -fno-tree-dce \
	-ffixed-r12 -ffixed-r13 \
	-mx32 -mpreferred-stack-boundary=3 -maddress-mode=long -mno-red-zone \
	-fstack-usage -DNANOSSH_STACK_BYTES=1024 -U_FORTIFY_SOURCE \
	-Iinc -I$(ADAPTER) -DPORT=$(PORT) -DNANOSSH_ENTER=nanossh_restart \
	-DNANOSSH_CONFIG_FILE='"net_linux_x86_64.h"' -nostdlib -static

benchmark: $(IMAGE)
	wc -c $(IMAGE)

$(IMAGE): $(CORE) $(ADAPTER)/net_linux_x86_64.c $(ADAPTER)/net_linux_x86_64.h \
	inc/stdint.h inc/string.h tiny.ld Makefile
	mkdir -p benchmark
	$(CC) $(CPPFLAGS) $(STRICT) $(SMALL) -c nanossh.c -o benchmark/core.o
	$(CC) -std=gnu99 $(WARN) $(SMALL) -c $(ADAPTER)/net_linux_x86_64.c -o benchmark/net.o
	$(CC) $(SMALL) benchmark/core.o benchmark/net.o -o $@.elf \
		-Wl,--gc-sections,--build-id=none,-z,norelro,--no-eh-frame-hdr \
		-Wl,-T,tiny.ld,--defsym=PORT=$(PORT)
	objcopy -O binary $@.elf $@
	chmod +x $@

test-benchmark: benchmark
	cd .. && bash tests/run_all.sh "$(CURDIR)/benchmark"
	$(PYTHON) ../tests/test_probes.py v37-stream --binary $(IMAGE)

test: $(TARGET)
	cd .. && bash tests/run_all.sh v37-stream
	$(PYTHON) ../tests/test_probes.py v37-stream
	$(PYTHON) ../tests/test_portable.py --version v37-stream

test-posix-small: posix-small
	cd .. && bash tests/run_all.sh "$(CURDIR)/posix-small"
	$(PYTHON) ../tests/test_probes.py v37-stream --binary $(POSIX_SMALL)

sanitize:
	$(PYTHON) ../tests/test_portable.py --version v37-stream --sanitize

# Big-endian and 32-bit targets under qemu (v33-portable/cross.nix)
cross:
	bash test_cross.sh

# Logins, a wrong password and malformed input under valgrind
valgrind: $(TARGET)
	PORT=$(PORT) bash test_valgrind.sh

clean:
	rm -f v36.o low.o v37.o $(TARGET) $(POSIX_SMALL) $(IMAGE) $(IMAGE).elf benchmark/*.o benchmark/*.su
