#!/usr/bin/env python3
"""Black-box TCP and recovery test for a built ForgeCache executable."""

import argparse
import socket
import subprocess
import tempfile
import time


def wait_for_server(port, process):
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"server exited early with status {process.returncode}")
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("server did not start within 5 seconds")


def request(sock, command):
    sock.sendall((command + "\r\n").encode("utf-8"))
    reply = bytearray()
    while not reply.endswith(b"\n"):
        chunk = sock.recv(4096)
        if not chunk:
            raise RuntimeError("server closed the connection before replying")
        reply.extend(chunk)
    return reply.decode("utf-8")


def stop(process):
    process.terminate()
    try:
        process.wait(timeout=3)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=3)


def start(executable, port, aof):
    process = subprocess.Popen(
        [executable, "--port", str(port), "--aof", aof],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    wait_for_server(port, process)
    return process


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", help="path to the ForgeCache executable")
    parser.add_argument("--port", type=int, default=16390)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="forgecache-integration-") as directory:
        aof = f"{directory}/test.aof"
        process = start(args.executable, args.port, aof)
        try:
            with socket.create_connection(("127.0.0.1", args.port), timeout=2) as client:
                assert request(client, "PING") == "+PONG\r\n"
                assert request(client, 'SET "hello key" "hello world"') == "+OK\r\n"
                assert request(client, 'GET "hello key"') == "$hello world\r\n"
                assert request(client, 'EXPIRE "hello key" 10') == ":1\r\n"
                assert request(client, "SET transient value EX 1") == "+OK\r\n"
                time.sleep(1.1)
                assert request(client, "GET transient") == "$-1\r\n"
                assert request(client, "SET malformed value EX 0").startswith("-ERR")
        finally:
            stop(process)

        process = start(args.executable, args.port, aof)
        try:
            with socket.create_connection(("127.0.0.1", args.port), timeout=2) as client:
                assert request(client, 'GET "hello key"') == "$hello world\r\n"
                assert request(client, "GET transient") == "$-1\r\n"
        finally:
            stop(process)

    print("TCP integration and AOF recovery passed.")


if __name__ == "__main__":
    main()
