# The default build needs only a C99 compiler, POSIX sockets and libc.
CC ?= cc
PORT ?= 2222
PYTHON ?= python3
SIZE ?= size
TARGET = nano_ssh_server
STRICT = -std=c99 -pedantic -Wall -Wextra -Werror
DEFS = -D_POSIX_C_SOURCE=200809L -DPORT=$(PORT)
CFLAGS ?= -Os
FILES = nanossh.c net_posix.c
DEPS = $(FILES) nanossh.h Makefile

# Reproducible, like-for-like size comparison on GCC 14 / GNU binutils.
# The same flags are applied to both cores. No architecture-specific code.
SMALL = -Oz -fno-unwind-tables -fno-asynchronous-unwind-tables \
        -fdata-sections -ffunction-sections -fno-pie \
        -fno-inline-functions-called-once -fno-move-loop-invariants \
        -fno-caller-saves -fno-tree-reassoc -fno-ssa-phiopt \
        -fira-region=all -fno-tree-ccp -fno-gcse -fno-cse-follow-jumps
ELF = -no-pie -s -Wl,-z,noseparate-code,-z,now,--gc-sections,--build-id=none

.PHONY: all clean compare tiny test sanitize probes
all: $(TARGET)

$(TARGET): $(DEPS)
	$(CC) $(CPPFLAGS) $(DEFS) $(CFLAGS) $(STRICT) $(FILES) $(LDFLAGS) -o $@

# Optional GNU/Linux build. Removing section headers needs binutils 2.41+.
tiny: $(DEPS)
	$(CC) $(CPPFLAGS) $(DEFS) $(SMALL) $(STRICT) $(FILES) $(LDFLAGS) $(ELF) -Wl,-z,nosectionheader -o $(TARGET)
	wc -c $(TARGET)

compare:
	$(CC) $(CPPFLAGS) $(STRICT) $(SMALL) -c ../v33-portable/nanossh.c -o v33.o
	$(CC) $(CPPFLAGS) $(STRICT) $(SMALL) -c nanossh.c -o v34.o
	$(SIZE) v33.o v34.o

test: $(TARGET)
	cd .. && bash tests/run_all.sh v34-compact
	$(PYTHON) ../tests/test_portable.py --version v34-compact

sanitize:
	$(PYTHON) ../tests/test_portable.py --version v34-compact --sanitize

probes: $(TARGET)
	$(PYTHON) ../tests/test_probes.py v34-compact

clean:
	rm -f $(TARGET) v33.o v34.o
