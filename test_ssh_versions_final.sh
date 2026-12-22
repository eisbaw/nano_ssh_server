#!/usr/bin/env bash
# Test SSH server versions with real SSH client
# All versions use port 2222, so we test sequentially

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Config
PORT=2222
PASSWORD="password123"
USER="user"

# Production versions validated end-to-end with a real SSH client.
VERSIONS=(
    "v0-vanilla:Baseline reference"
    "v17-from14:Custom crypto, dynamic"
    "v17-static2:Custom crypto, musl static"
    "v19-donna:Curve25519-donna"
    "v20-opt:Optimized dynamic"
    "v21-static:Recommended musl static"
    "v22-c25519:c25519 ladder, dynamic, libc-only"
    "v22-static:c25519 ladder, musl static"
    "v23-scratch:Smallest dynamic: from-scratch 378-line main"
    "v23-min:scratch main + nolibc freestanding, fully static"
    "v25-pack:v23-min + computed AES S-box + packed hash"
    "v26-genk:v25-pack + generated constants + ELF golf"
    "v27-onecurve:One Curve25519 implementation for KEX and signing"
    "v28-chapoly:chacha20-poly1305 on the Ed25519 field arithmetic"
    "v29-p256:P-256 key exchange and host key on one modular multiplier"
    "v30-chacha:Shared ChaCha20 add/XOR/rotate step"
    "v31-trim:v30-chacha trimmed by 669 bytes"
    "v32-asm:Smallest overall: v31-trim's server in hand-written assembly"
    "v33-portable:Portable: the same server with an ISO C99 core"
    "v37-stream:Portable streaming core in 1.5 KiB of static RAM"
)

# Stats
TOTAL=0
PASSED=0
FAILED=0
SKIPPED=0

echo "=============================================="
echo "   SSH Server Test Suite"
echo "   Port: $PORT | User: $USER | Pass: $PASSWORD"
echo "=============================================="
echo ""

# Test one version
test_version() {
    local ver_info="$1"
    local version=$(echo "$ver_info" | cut -d: -f1)
    local description=$(echo "$ver_info" | cut -d: -f2-)
    local binary="$(git rev-parse --show-toplevel 2>/dev/null || pwd)/$version/nano_ssh_server"

    ((TOTAL++))

    printf "${BLUE}[%2d/%2d]${NC} %-25s " "$TOTAL" "${#VERSIONS[@]}" "$version"

    # Check binary exists
    if [ ! -f "$binary" ]; then
        echo -e "${YELLOW}SKIP${NC} (not built)"
        ((SKIPPED++))
        return
    fi

    # Kill any existing server
    pkill -9 nano_ssh_server 2>/dev/null || true
    sleep 0.5

    # Start server (don't redirect output - some servers need it)
    cd "$(git rev-parse --show-toplevel 2>/dev/null || pwd)/$version"
    ./nano_ssh_server > /tmp/ssh_server_$version.log 2>&1 &
    local pid=$!

    # Wait for it to start (longer for RSA key gen)
    sleep 5

    # Test SSH connection (enable RSA for older versions)
    # -F none: bypass system ssh_config (NixOS uses options unknown to vanilla openssh)
    local result=$(sshpass -p "$PASSWORD" ssh \
        -F none \
        -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null \
        -o PubkeyAcceptedKeyTypes=+ssh-rsa \
        -o HostKeyAlgorithms=+ssh-rsa \
        -o ConnectTimeout=3 \
        -p $PORT \
        "$USER@localhost" \
        "echo 'Hello World'" 2>&1 || true)

    # Kill server
    kill -9 $pid 2>/dev/null || true
    pkill -9 nano_ssh_server 2>/dev/null || true
    sleep 0.5

    # Check result
    if echo "$result" | grep -q "Hello World"; then
        echo -e "${GREEN}PASS${NC} ✅"
        ((PASSED++))
    else
        echo -e "${RED}FAIL${NC} ❌"
        ((FAILED++))
        if [ -n "$VERBOSE" ]; then
            echo "       $(echo "$result" | head -1)"
        fi
    fi

    cd "$(git rev-parse --show-toplevel 2>/dev/null || pwd)"
}

# Run tests
for ver_info in "${VERSIONS[@]}"; do
    test_version "$ver_info"
done

# Summary
echo ""
echo "=============================================="
echo "                 RESULTS"
echo "=============================================="
echo ""
printf "Total:   %2d\n" "$TOTAL"
printf "${GREEN}Passed:  %2d${NC}\n" "$PASSED"
printf "${RED}Failed:  %2d${NC}\n" "$FAILED"
printf "${YELLOW}Skipped: %2d${NC}\n" "$SKIPPED"
echo ""

if [ $PASSED -gt 0 ]; then
    PERCENT=$((PASSED * 100 / (PASSED + FAILED)))
    if [ $FAILED -eq 0 ]; then
        echo -e "${GREEN}✅ All built versions pass!${NC}"
    else
        echo -e "${YELLOW}⚠️  $PASSED/$((PASSED+FAILED)) tests passed ($PERCENT%)${NC}"
    fi
fi

echo ""
echo "=============================================="

# Fail if any tested version failed, or if none ran at all.
[ $FAILED -eq 0 ] && [ $PASSED -gt 0 ]
