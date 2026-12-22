#!/usr/bin/env python3
"""Measure peak resident anonymous RAM for the twelve smallest README builds,
or for the builds named on the command line.

Run on an isolated Linux x86-64 test machine with port 2222 free. The
servers bind all interfaces. Only the server process is measured.
"""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BUILDS = (
    "v32-asm", "v35-slim/benchmark", "v31-trim", "v36-lean/benchmark",
    "v37-stream/benchmark", "v30-chacha", "v29-p256", "v33-portable",
    "v28-chapoly", "v37-stream/posix-small", "v35-slim/posix-small",
    "v27-onecurve",
)


def build(name):
    version, _, variant = name.partition("/")
    exe = ROOT / name / "nano_ssh_server"
    subprocess.run(["make", "-sB", "-C", ROOT / version, "CC=gcc", "PORT=2222",
                    variant or exe.name], check=True, stdout=subprocess.DEVNULL)
    return exe


def trial(exe, env):
    # Keep argv and environment small and the same across all builds.
    with subprocess.Popen(["./nano_ssh_server"], cwd=exe.parent, env={},
                          stdin=subprocess.DEVNULL) as server:
        rollup = Path(f"/proc/{server.pid}/smaps_rollup")
        peak = 0

        def sample():
            nonlocal peak
            if server.poll() is not None:
                raise RuntimeError(f"{exe} exited with status {server.returncode}")
            for line in rollup.read_text().splitlines():
                if line.startswith("Anonymous:"):
                    peak = max(peak, int(line.split()[1]))
                    return
            raise RuntimeError(f"No Anonymous field in {rollup}")

        try:
            # Wait for our own server to block in accept (43) or accept4
            # (288) on Linux x86-64. A readiness connection would change
            # which stack is used by the first real login.
            syscall = Path(f"/proc/{server.pid}/syscall")
            deadline = time.monotonic() + 15
            while True:
                sample()
                if syscall.read_text().partition(" ")[0] in ("43", "288"):
                    break
                if time.monotonic() >= deadline:
                    raise TimeoutError(f"{exe} did not reach accept")
                time.sleep(0.001)

            # Some builds switch to a private stack after the first connection.
            for _ in range(2):
                cmd = ["ssh", "-F", "none", "-q", "-T", "-oStrictHostKeyChecking=no",
                       "-oUserKnownHostsFile=/dev/null",
                       "-oPreferredAuthentications=password",
                       "-oNumberOfPasswordPrompts=1", "-oConnectTimeout=10",
                       "-p", "2222", "user@127.0.0.1"]
                with subprocess.Popen(cmd, stdin=subprocess.DEVNULL,
                                      stdout=subprocess.PIPE, env=env) as client:
                    try:
                        deadline = time.monotonic() + 30
                        while client.poll() is None:
                            sample()
                            if time.monotonic() >= deadline:
                                raise TimeoutError(f"Login timed out for {exe}")
                            time.sleep(0.001)
                        sample()
                        if b"Hello World" not in client.stdout.read():
                            raise RuntimeError(f"Login failed for {exe}")
                    finally:
                        if client.poll() is None:
                            client.kill()
            return peak
        finally:
            server.terminate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runs", type=int, default=10)
    parser.add_argument("builds", nargs="*", default=BUILDS,
                        help="builds to measure, e.g. v37-stream/benchmark")
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    with tempfile.TemporaryDirectory() as tmp:
        ask = Path(tmp) / "askpass"
        ask.write_text("#!/bin/sh\necho password123\n")
        ask.chmod(0o700)
        env = dict(os.environ, SSH_ASKPASS=str(ask), SSH_ASKPASS_REQUIRE="force",
                   DISPLAY=":0")
        print("Build                    File bytes   Peak KiB   Individual peaks (KiB)")
        for name in args.builds:
            exe = build(name)
            peaks = [trial(exe, env) for _ in range(args.runs)]
            print(f"{name:25} {exe.stat().st_size:9} {max(peaks):10}   {peaks}",
                  flush=True)


if __name__ == "__main__":
    main()
