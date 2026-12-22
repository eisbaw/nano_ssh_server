#!/usr/bin/env bash
# test_valgrind.sh - the POSIX server (make) under valgrind's memcheck:
# OpenSSH logins, a wrong password, a malformed packet, a packet that
# announces an absurd length and random bytes, one connection after
# another on one server process.  Then the summary, which must show no
# memory errors and no heap block at all: the core allocates nothing.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
port=${PORT:-2222}
logins=${LOGINS:-3}
log=$(mktemp)
valgrind --error-exitcode=99 --leak-check=full --show-leak-kinds=all \
    --track-origins=yes --log-file="$log" "$here/nano_ssh_server" &
server=$!
trap '[ -n "$server" ] && kill "$server" 2>/dev/null; rm -f "$log"' EXIT

login() {       # login <password>: what the OpenSSH client prints
    sshpass -p "$1" ssh -o StrictHostKeyChecking=no \
        -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR \
        -o PreferredAuthentications=password -o PubkeyAuthentication=no \
        -o NumberOfPasswordPrompts=1 -o ConnectTimeout=120 \
        -p "$port" user@localhost 2>&1 || true
}

send() {        # send <bytes>: one connection that sends them and closes
    exec 3<>"/dev/tcp/127.0.0.1/$port"
    printf "$1" >&3
    exec 3>&-
}

fail=0
for try in $(seq 30); do                # the start-up is slow under valgrind
    sleep 1
    (exec 3<>"/dev/tcp/127.0.0.1/$port") 2>/dev/null && break
done
for i in $(seq "$logins"); do
    case $(login password123) in
    *"Hello World"*) echo "login $i: Hello World" ;;
    *) echo "login $i: FAIL"; fail=1 ;;
    esac
done
case $(login wrong-password) in
*"Hello World"*) echo "wrong password: FAIL - accepted"; fail=1 ;;
*) echo "wrong password: refused" ;;
esac
send 'SSH-2.0-probe\r\n\0\0\0\014\012\024junk\0\0\0\0\0\0\0\0\0\0'
send 'SSH-2.0-probe\r\n\177\377\377\377\004'
head -c 4096 /dev/urandom > "$log.rnd"
exec 3<>"/dev/tcp/127.0.0.1/$port"; cat "$log.rnd" >&3; exec 3>&-
rm -f "$log.rnd"
case $(login password123) in            # still serving after all that
*"Hello World"*) echo "login after malformed input: Hello World" ;;
*) echo "login after malformed input: FAIL"; fail=1 ;;
esac

kill -TERM "$server"
wait "$server" 2>/dev/null || true
server=
grep -E 'ERROR SUMMARY|total heap usage|in use at exit' "$log"
grep -q 'ERROR SUMMARY: 0 errors' "$log" || fail=1
grep -q 'in use at exit: 0 bytes' "$log" || fail=1
[ $fail = 0 ] && echo "v37-stream valgrind: PASS" || echo "v37-stream valgrind: FAIL"
exit $fail
