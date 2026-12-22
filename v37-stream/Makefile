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

.PHONY: all clean compare benchmark test test-benchmark sanitize posix-small test-posix-small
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

test: $(TARGET)
	cd .. && bash tests/run_all.sh v37-stream
	$(PYTHON) ../tests/test_probes.py v37-stream
	$(PYTHON) ../tests/test_portable.py --version v37-stream

test-posix-small: posix-small
	cd .. && bash tests/run_all.sh "$(CURDIR)/posix-small"
	$(PYTHON) ../tests/test_probes.py v37-stream --binary $(POSIX_SMALL)

sanitize:
	$(PYTHON) ../tests/test_portable.py --version v37-stream --sanitize

clean:
	rm -f v36.o low.o v37.o $(TARGET) $(POSIX_SMALL) $(IMAGE) $(IMAGE).elf benchmark/*.o benchmark/*.su
