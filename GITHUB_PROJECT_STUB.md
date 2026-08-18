# ForgeCache — in-memory cache server

ForgeCache is a C++17, Redis-inspired key-value store built to explore systems fundamentals in a focused codebase. It serves a small TCP protocol and combines an in-memory hash map, TTL expiration, LRU eviction, and a crash-recoverable append-only log.

## What it demonstrates

- Event-driven network programming with non-blocking sockets and `poll(2)`
- State management with hash-map lookup plus linked-list LRU ordering
- Concurrent component design: a mutex-protected store with a clear transport/persistence boundary
- Durability reasoning: write-ahead AOF records are `fsync`ed before a mutation is acknowledged
- Recovery correctness: expiry timestamps are persisted as absolute deadlines, so restarts do not reset TTLs
- Testing beyond units: a black-box test exercises TCP commands, expiry, shutdown, and AOF replay

## Technical snapshot

| Area | Implementation |
| --- | --- |
| Language | C++17 |
| Network model | Single-threaded non-blocking `poll(2)` event loop |
| Commands | `PING`, `GET`, `SET [EX]`, `DEL`, `EXPIRE` |
| Eviction | LRU at a configurable entry limit |
| Persistence | Append-only write-ahead log with per-write `fsync` |
| Verification | C++ unit tests and Python TCP integration/recovery test |

## Run it

```sh
make test
./build/forgecache --port 6390 --aof forgecache.aof
```

## Engineering choices worth discussing

The project deliberately favors clarity and correctness over maximum throughput. A single `poll` loop makes connection state and partial writes manageable without a thread per client. Per-command `fsync` gives strong durability for acknowledged mutations but is expensive, so batching or AOF rewrite would be the next performance-oriented step. LRU access order is not persisted, which is a reasonable simplification for a cache but makes exact post-restart eviction order non-deterministic.

## Next extensions

- AOF compaction and snapshots
- RESP framing and pipelining
- Background expiry scheduling
- Metrics, authentication, and TLS
- Replication and partitioning

This repository is intentionally small enough to read end-to-end while leaving room for those production-oriented extensions.
