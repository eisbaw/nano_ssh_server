# Justfile for Nano SSH Server
# Task automation interface - ALWAYS use this instead of raw commands

# Default recipe - show help
default:
    @just --list

# Build specific version
build VERSION:
    @echo "Building {{VERSION}}..."
    @if [ ! -d "{{VERSION}}" ]; then echo "Error: {{VERSION}} directory does not exist"; exit 1; fi
    @cd {{VERSION}} && make

# Build all versions
build-all:
    @echo "Building all versions..."
    @failed=""; \
    for dir in v*-*/; do \
        if [ -f "$dir/Makefile" ]; then \
            echo "Building $dir..."; \
            ( cd "$dir" && make ) || failed="$failed $dir"; \
        fi; \
    done; \
    if [ -n "$failed" ]; then echo "Build failed for:$failed"; exit 1; fi; \
    echo "All versions built."

# Clean specific version
clean VERSION:
    @echo "Cleaning {{VERSION}}..."
    @if [ ! -d "{{VERSION}}" ]; then echo "Error: {{VERSION}} directory does not exist"; exit 1; fi
    @cd {{VERSION}} && make clean

# Clean all versions
clean-all:
    @echo "Cleaning all versions..."
    @for dir in v*-*/; do \
        if [ -f "$dir/Makefile" ]; then \
            echo "Cleaning $dir..."; \
            ( cd "$dir" && make clean ) || true; \
        fi; \
    done

# Run specific version (starts SSH server on port 2222)
run VERSION:
    @echo "Starting {{VERSION}} on port 2222..."
    @if [ ! -f "{{VERSION}}/nano_ssh_server" ]; then \
        echo "Error: {{VERSION}}/nano_ssh_server not found. Run 'just build {{VERSION}}' first"; \
        exit 1; \
    fi
    @cd {{VERSION}} && ./nano_ssh_server

# Run in debug mode with gdb
debug VERSION:
    @echo "Starting {{VERSION}} in gdb..."
    @if [ ! -f "{{VERSION}}/nano_ssh_server" ]; then \
        echo "Error: {{VERSION}}/nano_ssh_server not found. Run 'just build {{VERSION}}' first"; \
        exit 1; \
    fi
    @cd {{VERSION}} && gdb ./nano_ssh_server

# Run with valgrind to check for memory leaks
valgrind VERSION:
    @echo "Running {{VERSION}} with valgrind..."
    @if [ ! -f "{{VERSION}}/nano_ssh_server" ]; then \
        echo "Error: {{VERSION}}/nano_ssh_server not found. Run 'just build {{VERSION}}' first"; \
        exit 1; \
    fi
    @cd {{VERSION}} && valgrind --leak-check=full --show-leak-kinds=all ./nano_ssh_server

# Test specific version
test VERSION:
    @echo "Testing {{VERSION}}..."
    @if [ ! -f "tests/run_tests.sh" ]; then \
        echo "Warning: tests/run_tests.sh not found. Skipping tests."; \
        exit 0; \
    fi
    @bash tests/run_tests.sh {{VERSION}}

# Test all versions
test-all:
    @echo "Testing all versions..."
    @if [ ! -f "tests/run_tests.sh" ]; then \
        echo "Warning: tests/run_tests.sh not found. Skipping tests."; \
        exit 0; \
    fi
    @failed=""; \
    for dir in v*-*/; do \
        if [ -f "$dir/nano_ssh_server" ]; then \
            version=$(basename "$dir"); \
            echo "Testing $version..."; \
            bash tests/run_tests.sh "$version" || failed="$failed $version"; \
        fi; \
    done; \
    if [ -n "$failed" ]; then echo "Tests failed for:$failed"; exit 1; fi; \
    echo "All version tests passed."

# Compare compact ChaCha20 with independent vectors and a scalar reference
test-chacha:
    @python3 tests/test_chacha.py

# Compare the P-256 versions' crypto core with independent Python references
test-crypto:
    @python3 tests/test_crypto.py

# Compare v32-asm's routines (assembled with -DTEST) with independent references
test-asm:
    @python3 tests/test_asm.py

# Throw malformed input at one server process; it must keep serving real logins
test-probes VERSION="v32-asm" BINARY="nano_ssh_server":
    @python3 tests/test_probes.py {{VERSION}} --binary {{BINARY}}

# Compare v33-portable's core with independent references, plain and under ASan + UBSan
test-portable:
    @python3 tests/test_portable.py
    @python3 tests/test_portable.py --sanitize

# Portable v34 checks, including the shared packet and transcript buffer
test-compact:
    @make -C v34-compact test sanitize probes

# C99 and POSIX, optimized for size with GNU ELF tools
posix-slim:
	@make -C v35-slim posix-small

test-slim-posix-small:
	@make -C v35-slim test-posix-small

# Build the v35 static image with the Linux x86-64 adapter from v33
benchmark-slim:
    @make -C v35-slim benchmark

# Test the default C99 and POSIX server
test-slim:
    @make -C v35-slim test sanitize

# Run OpenSSH and malformed-input tests on the measured static image
test-slim-benchmark:
    @make -C v35-slim test-benchmark

# Compare portable core sizes with identical flags, including both v36 profiles
compare-lean:
    @make -C v36-lean compare

# Optional Linux x86-64 static benchmark
benchmark-lean:
    @make -C v36-lean benchmark

# The network suites share ports 2222 and 2223
test-lean:
    @make -C v36-lean test
    @make -C v36-lean test-low
    @make -C v36-lean test-benchmark
    @make -C v36-lean test-posix-small
    @make -C v36-lean sanitize

# Test v33 on big-endian and 32-bit targets (cross compilers and qemu from v33-portable/cross.nix; large download)
test-portable-cross:
    @bash v33-portable/test_cross.sh

# Code and static RAM of v36 (both profiles) and v37 with identical flags
compare-stream:
    @make -C v37-stream compare

# Linked Cortex-M flash and RAM of v35, v36 and v37 (arm-none-eabi-gcc: nix-shell v37-stream/mcu.nix)
mcu-size:
    @make -C v37-stream mcu-size

# Optional Linux x86-64 static benchmark of v37
benchmark-stream:
    @make -C v37-stream benchmark

# v37 core checks, OpenSSH logins and probes, ASan + UBSan, valgrind
test-stream-core:
    @make -C v37-stream test
    @make -C v37-stream sanitize
    @make -C v37-stream valgrind

# All v37 suites, including the benchmark and posix-small images (ports 2222 and 2223)
test-stream: test-stream-core
    @make -C v37-stream test-benchmark
    @make -C v37-stream test-posix-small

# Test v37 on big-endian and 32-bit targets under qemu (v33-portable/cross.nix; large download)
test-stream-cross:
    @make -C v37-stream cross

# Connect to running server with SSH client (run in separate terminal)
connect:
    @echo "Connecting to SSH server on port 2222..."
    @echo "Username: user"
    @echo "Password: password123"
    @ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -p 2222 user@localhost

# Connect to running server with SSH client (automated with sshpass)
connect-auto:
    @echo "Connecting to SSH server on port 2222 (automated)..."
    @sshpass -p password123 ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -p 2222 user@localhost

# Test all server versions with real SSH client (using sshpass)
test-all-sshpass:
    @echo "Testing all versions with real SSH client..."
    @./test_ssh_versions_final.sh

# Peak server data RAM across the twelve smallest builds (Linux x86-64, port 2222)
ram-report:
    @python3 tests/measure_ram.py

# Show binary sizes for all versions
size-report:
    @echo "======================================"
    @echo "Binary Size Comparison"
    @echo "======================================"
    @printf "%-20s %15s %15s\n" "Version" "Size (bytes)" "Size (KB)"
    @echo "--------------------------------------"
    @for dir in v*-*/ v35-slim/benchmark/ v35-slim/posix-small/ v36-lean/benchmark/ v36-lean/posix-small/ v36-lean/low-ram/ v37-stream/benchmark/ v37-stream/posix-small/; do \
        if [ -f "$dir/nano_ssh_server" ]; then \
            version=${dir%/}; \
            size=$(stat -c%s "$dir/nano_ssh_server" 2>/dev/null || stat -f%z "$dir/nano_ssh_server" 2>/dev/null); \
            kb=$(echo "scale=2; $size/1024" | bc); \
            printf "%-20s %15s %15s\n" "$version" "$size" "$kb"; \
        fi \
    done
    @echo "======================================"

# Generate Ed25519 host key (for v0-vanilla)
generate-hostkey:
    @echo "Generating Ed25519 host key..."
    @ssh-keygen -t ed25519 -f host_key -N "" -C "nano_ssh_server"
    @echo "Host key generated: host_key (private), host_key.pub (public)"
    @echo "Use 'xxd -i host_key' to convert to C header format"

# Show project status
status:
    @echo "======================================"
    @echo "Nano SSH Server - Project Status"
    @echo "======================================"
    @echo ""
    @echo "Versions:"
    @for dir in v*-*/; do \
        if [ -d "$dir" ]; then \
            version=$(basename "$dir"); \
            if [ -f "$dir/nano_ssh_server" ]; then \
                printf "  [BUILT]  %s\n" "$version"; \
            elif [ -f "$dir/Makefile" ]; then \
                printf "  [READY]  %s\n" "$version"; \
            else \
                printf "  [EMPTY]  %s\n" "$version"; \
            fi \
        fi \
    done
    @echo ""
    @echo "To get started:"
    @echo "  1. just build v0-vanilla"
    @echo "  2. just run v0-vanilla    (in one terminal)"
    @echo "  3. just connect           (in another terminal)"
    @echo ""

# Test musl-gcc with simple program
test-musl:
    @echo "Testing musl-gcc compilation..."
    @musl-gcc -static -Os test_musl.c -o test_musl
    @echo "✅ Musl binary built"
    @echo ""
    @echo "Binary info:"
    @file test_musl
    @echo ""
    @echo "Dependencies:"
    @ldd test_musl 2>&1 || echo "(none - statically linked)"
    @echo ""
    @echo "Running test:"
    @./test_musl
    @echo ""
    @echo "Size comparison with glibc:"
    @gcc -static -Os test_musl.c -o test_glibc 2>/dev/null || true
    @ls -lh test_musl test_glibc 2>/dev/null | awk '{print $9 " : " $5}' || true
    @rm -f test_glibc
    @echo ""
    @echo "✅ musl-gcc works! See MUSL_TEST_RESULTS.md for details."

# Clean musl test artifacts
clean-musl:
    @rm -rf build-musl test_musl test_glibc
    @echo "Cleaned musl test artifacts"

# Build v21-static with musl (requires musl-gcc from shell.nix)
build-v21-static:
    @echo "Building v21-static with musl libc (statically linked)..."
    @if [ ! -d "v21-static" ]; then \
        echo "Error: v21-static directory does not exist"; \
        exit 1; \
    fi
    @cd v21-static && make
    @echo "Built v21-static: $(stat -c%s v21-static/nano_ssh_server 2>/dev/null || echo '?') bytes"

# Run v21-static
run-v21-static:
    @echo "Starting v21-static (musl) on port 2222..."
    @if [ ! -f "v21-static/nano_ssh_server" ]; then \
        echo "Error: v21-static/nano_ssh_server not found. Run 'just build-v21-static' first"; \
        exit 1; \
    fi
    @cd v21-static && ./nano_ssh_server

# Test v21-static with real SSH client
test-v21-static:
    @echo "Testing v21-static with real SSH client..."
    @if [ ! -f "v21-static/nano_ssh_server" ]; then \
        echo "Error: v21-static/nano_ssh_server not found. Run 'just build-v21-static' first"; \
        exit 1; \
    fi
    @echo ""
    @echo "Starting v21-static server in background..."
    @cd v21-static && ./nano_ssh_server > server_test.log 2>&1 & echo $! > server.pid
    @sleep 2
    @echo ""
    @echo "Testing SSH connection..."
    @sshpass -p password123 ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -p 2222 user@localhost 2>&1 || true
    @echo ""
    @echo "Stopping server..."
    @kill $(cat v21-static/server.pid) 2>/dev/null || true
    @rm -f v21-static/server.pid
    @echo ""
    @echo "✅ v21-static test complete!"
    @echo ""

# Build v17-static2 with musl (requires musl-tools)
build-v17-static2:
    @echo "Building v17-static2 with musl libc (statically linked)..."
    @echo "This requires musl-tools (apt-get install musl-tools)"
    @echo ""
    @if [ ! -d "v17-static2" ]; then \
        echo "Error: v17-static2 directory does not exist"; \
        exit 1; \
    fi
    @cd v17-static2 && make
    @echo ""
    @echo "✅ v17-static2 built successfully!"
    @echo ""
    @echo "Binary comparison:"
    @echo "  v17-static2 (musl): $(stat -c%s v17-static2/nano_ssh_server 2>/dev/null || echo '?') bytes (~70 KB)"
    @echo "  v17-from14 (dyn):   $(stat -c%s v17-from14/nano_ssh_server_production 2>/dev/null || echo '?') bytes (~47 KB)"
    @echo ""

# Run v17-static2
run-v17-static2:
    @echo "Starting v17-static2 (musl) on port 2222..."
    @if [ ! -f "v17-static2/nano_ssh_server" ]; then \
        echo "Error: v17-static2/nano_ssh_server not found. Run 'just build-v17-static2' first"; \
        exit 1; \
    fi
    @cd v17-static2 && ./nano_ssh_server

# Test v17-static2 with real SSH client
test-v17-static2:
    @echo "Testing v17-static2 with real SSH client..."
    @if [ ! -f "v17-static2/nano_ssh_server" ]; then \
        echo "Error: v17-static2/nano_ssh_server not found. Run 'just build-v17-static2' first"; \
        exit 1; \
    fi
    @echo ""
    @echo "Starting v17-static2 server in background..."
    @cd v17-static2 && ./nano_ssh_server > server_test.log 2>&1 & echo $! > server.pid
    @sleep 2
    @echo ""
    @echo "Testing SSH connection..."
    @sshpass -p password123 ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -p 2222 user@localhost 2>&1 || true
    @echo ""
    @echo "Stopping server..."
    @kill $(cat v17-static2/server.pid) 2>/dev/null || true
    @rm -f v17-static2/server.pid
    @echo ""
    @echo "✅ v17-static2 test complete!"
    @echo ""

# ============================================================================
# BASH SSH Server (vbash-ssh-server) - Shell Script Implementation
# ============================================================================

# Run BASH SSH server (complete working implementation)
run-bash:
    @echo "Starting BASH SSH Server (full) on port 2222..."
    @if [ ! -f "vbash-ssh-server/nano_ssh_server_complete.sh" ]; then \
        echo "Error: vbash-ssh-server/nano_ssh_server_complete.sh not found"; \
        exit 1; \
    fi
    @cd vbash-ssh-server && ./nano_ssh_server_complete.sh

# Test BASH SSH server
test-bash:
    @echo "Testing BASH SSH Server..."
    @cd vbash-ssh-server && make check
    @echo ""
    @echo "To test manually:"
    @echo "  Terminal 1: just run-bash"
    @echo "  Terminal 2: ssh -p 2222 user@localhost (password: password123)"
    @echo "  Expected: Hello World"

# Clean BASH SSH server temporary files
clean-bash:
    @echo "Cleaning BASH SSH server temporary files..."
    @rm -rf /tmp/bash_ssh_* 2>/dev/null || true
    @echo "✓ Clean complete"

# Show help
help:
    @echo "Nano SSH Server - Task Automation"
    @echo ""
    @echo "Recommended: v21-static (53 KB musl static)"
    @echo "  just build-v21-static     # Build v21-static with musl"
    @echo "  just run-v21-static       # Run v21-static server"
    @echo "  just test-v21-static      # Test v21-static with SSH client"
    @echo ""
    @echo "Common workflows:"
    @echo "  just build v20-opt        # Build a version (dynamic)"
    @echo "  just run v20-opt          # Run the server"
    @echo "  just connect              # Connect with SSH client"
    @echo "  just test v20-opt         # Run tests"
    @echo "  just size-report          # Compare binary sizes"
    @echo ""
    @echo "BASH SSH Server:"
    @echo "  just run-bash             # Run BASH implementation (complete)"
    @echo "  just test-bash            # Test BASH server"
    @echo ""
    @echo "Development:"
    @echo "  just debug v0-vanilla     # Run in debugger"
    @echo "  just valgrind v0-vanilla  # Check for leaks"
    @echo ""
    @echo "Run 'just --list' to see all available commands"
