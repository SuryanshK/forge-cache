# ForgeCache

ForgeCache is a compact, Redis-inspired in-memory key-value store written in C++17. It exposes a TCP server with a deliberately small line protocol, per-key TTLs, capacity-bounded LRU eviction, and an append-only file (AOF) that recovers acknowledged writes after a crash or restart.

It is a systems-learning project, not a Redis replacement. The implementation keeps the important boundaries visible: socket event handling, synchronization, eviction policy, expiration, and write-ahead durability are separate components that can be extended independently.

## Features

- Non-blocking TCP server driven by `poll(2)`; one event-loop thread serves many clients.
- Thread-safe in-memory store guarded by a mutex.
- `GET`, `SET`, `DEL`, `EXPIRE`, and `PING` commands.
- TTL expiration checked lazily on access and cleaned before insertions/capacity reporting.
- LRU eviction when `--max-entries` is reached.
- Write-ahead AOF: `SET`, successful `DEL`, and successful `EXPIRE` are appended and `fsync`ed before the in-memory mutation is applied.
- Startup AOF replay, including absolute expiration deadlines so downtime consumes TTL correctly.
- Unit tests plus a black-box TCP/restart recovery test.

## Build and test

Requirements: a C++17 compiler, `make`, and Python 3 for the TCP integration test. CMake 3.16+ is optional and supported.

```sh
cd forgecache
make build
make test
```

The same operations are available as scripts:

```sh
./scripts/build.sh
./scripts/test.sh
./scripts/run.sh --port 6390 --aof forgecache.aof --max-entries 100000
```

With CMake:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The server defaults to port `6390`, an AOF named `forgecache.aof` in the working directory, and `100000` in-memory entries. Run `./build/forgecache --help` for the complete option list.

## Try it

Start the server in one terminal:

```sh
./build/forgecache --port 6390 --aof ./forgecache.aof
```

Then use the included manual client in another:

```sh
python3 LiveTest.py --port 6390
```

Or use `nc` directly:

```text
nc 127.0.0.1 6390
PING		// e.g. OUT: PONG
SET user:42 Ada
GET user:42
SET "display name" "Ada Lovelace" EX 60
EXPIRE user:42 300
DEL user:42
```

Each command must end in `\r\n` (a newline also works for interactive testing). Replies are newline-delimited: `+OK`, `+PONG`, `:<integer>`, `$<value>`, `$-1` for a miss, or `-ERR <message>`.

## Wire protocol

| Command | Meaning | Success reply |
| --- | --- | --- |
| `PING` | Health check | `+PONG` |
| `GET key` | Read a live value | `$value`, or `$-1` |
| `SET key value [EX seconds]` | Store a value, optionally with a positive TTL | `+OK` |
| `DEL key` | Remove a live key | `:1`, or `:0` |
| `EXPIRE key seconds` | Set a non-negative TTL on a live key | `:1`, or `:0` |

Tokens may be double-quoted to contain spaces. Within a quoted token, `\` escapes the next character. Keys cannot be empty and values cannot contain line breaks; that restriction keeps the line-oriented request and reply framing unambiguous. `SET ... EX` requires a positive number; `EXPIRE ... 0` expires the key immediately.

## Architecture

```text
TCP clients
    │ line requests / line replies
    ▼
poll(2) event loop ──► command parser ──► Store
                                 │            │
                                 ▼            ├─ hash map: key → value + expiry + LRU iterator
                           AOF write + fsync   └─ list: most-recent → least-recent
                                 │
                                 ▼
                             append-only file ──► replay on startup
```

### Core design principles

- **Keep the protocol intentionally small.** The server is easy to inspect and test before adding RESP compatibility, transactions, or replication.
- **Separate policy from transport.** `Store` owns TTL/LRU policy; `Server` owns sockets and protocol; `AofLog` owns on-disk records.
- **Acknowledge only durable mutations.** The server writes and synchronizes a log record before changing memory and returning success.
- **Bound exposed resources.** Client request buffers are capped at 64 KiB and queued reply buffers at 1 MiB; excessive input gets an error and the connection closes after the reply.
- **Prefer deterministic recovery.** The AOF uses hex-encoded key/value fields and absolute epoch-millisecond deadlines, so arbitrary spaces and expired TTLs replay correctly.

## Design decisions and trade-offs

| Decision | Benefit | Cost / limitation |
| --- | --- | --- |
| `poll(2)` event loop | No thread per connection; easy to reason about connection state | One slow command or disk sync stalls all clients; use worker shards or async I/O for higher throughput |
| Mutex-protected store | Safe direct use from multiple threads | Coarse lock limits parallel writes |
| Hash map + linked LRU list | Average O(1) get/set/delete/touch | No byte-level memory accounting; capacity is entry count only |
| Lazy TTL cleanup | No background expiry worker | Expired entries may occupy memory until an access, insertion, or `size()` cleanup pass |
| AOF + `fsync` per mutation | An acknowledged mutation survives process/host crash under normal filesystem guarantees | High write latency and unbounded log growth; compaction is not implemented |
| Absolute system-clock expiry in AOF | Restart does not reset TTLs | Large wall-clock adjustments can shift expiry; a production system needs clock monitoring or monotonic-time metadata |
| Simple line protocol | Easy to exercise with `nc` and small clients | Not RESP-compatible and values cannot include newlines |

The AOF is write-ahead for client-visible successful commands: if logging or `fsync` fails, the command returns `-ERR persistence failure` and is not applied to memory. A crash after the AOF sync but before the response can leave an operation persisted even though the client did not receive success; clients should make retryable writes idempotent when that distinction matters.

LRU access order is intentionally not persisted. Replay restores the final write/delete history and applies the configured capacity, but post-restart eviction order may differ from the instant before shutdown because reads are not logged.

## Repository layout

```text
src/                 server, store, protocol, persistence, entry point
tests/               unit and TCP/recovery tests
scripts/             build, test, and run wrappers
store.hpp            in-memory store interface
protocol.hpp         protocol model and parser interface
persistence.hpp      append-only log interface
server.hpp           TCP server interface
LiveTest.py          small manual client
```

## Current boundaries and next steps

ForgeCache binds to all interfaces and has no authentication, TLS, ACLs, snapshots, AOF compaction, metrics, replication, clustering, or RESP support. Do not expose it to an untrusted network.

Natural extensions are: background expiration with a min-heap or timing wheel, an AOF rewrite/compaction pass, response framing with explicit lengths, snapshotting, command metrics, authentication/TLS, and replica synchronization. Each can be introduced behind the existing component boundaries.
