#!/usr/bin/env python3
"""Small manual ForgeCache client. Start the server first, then run this file."""

import argparse
import socket


def request(sock, command):
    sock.sendall((command + "\r\n").encode("utf-8"))
    reply = bytearray()
    while not reply.endswith(b"\n"):
        reply.extend(sock.recv(4096))
    return reply.decode("utf-8").rstrip()


parser = argparse.ArgumentParser()
parser.add_argument("--port", type=int, default=6390)
args = parser.parse_args()

with socket.create_connection(("127.0.0.1", args.port), timeout=3) as client:
    for command in [
        "PING",
        "SET foo bar",
        "GET foo",
        'SET "a key" "a value with spaces" EX 10',
        'GET "a key"',
        "DEL foo",
    ]:
        print(f"> {command}")
        print(request(client, command))
