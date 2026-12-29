# MiniRedis

A small in-memory key-value server written in C++20, inspired by Redis. Many clients can connect over TCP at the same time to store, read and expire keys. It uses only the C++ standard library and POSIX sockets.

## Features

- Handles many clients at once with a thread pool
- LRU cache built from a hash map and a doubly linked list, with O(1) average get and put
- Key expiry: checked on access, and also cleaned up by a background thread
- Saves data to disk every 30 seconds and on shutdown, and loads it again on start
- Clear errors for bad commands, over-long lines and too many clients
- Command-line client and load-test program included

## Build and run

You need a C++20 compiler and `make`. Tested on macOS (Apple M3).

```bash
make
./build/miniredis-server
```

In a second terminal:

```bash
./build/miniredis-client
```

```text
> SET name Kashish Kapoor
OK
> GET name
VALUE Kashish Kapoor
> EXPIRE name 60
INT 1
> TTL name
INT 60
```

Server options: `--port` (6380), `--capacity` (10000 keys), `--max-clients` (64), `--file` (data/miniredis.snapshot).

## Commands

| Command | Reply |
|---|---|
| `SET key value` | `OK`. The value may contain spaces. Clears any old expiry |
| `GET key` | `VALUE ...` or `NIL` |
| `DEL key` | `INT 1` if deleted, `INT 0` if missing |
| `EXISTS key` | `INT 1` or `INT 0` |
| `EXPIRE key seconds` | `INT 1`, or `INT 0` if the key is missing |
| `TTL key` | Seconds left, `INT -1` for no expiry, `INT -2` for no key |
| `KEYS` | Number of keys, then the keys |
| `STATS` | Key count, capacity, hits, misses, evictions, expired |
| `QUIT` | `BYE`, then disconnects |

Errors start with `ERR`.

## Design

```text
client -> Server -> ThreadPool -> CommandProcessor -> Store -> LruCache
                                                        |
                         background thread: expiry + SnapshotFile
```

| File | Job |
|---|---|
| `lru_cache.hpp` | Hash map + doubly linked list |
| `store.cpp` | Thread safety, expiry and statistics |
| `command_processor.cpp` | Turns text commands into store operations |
| `thread_pool.cpp` | Fixed number of worker threads |
| `connection.cpp` | Reads and writes lines on a TCP socket |
| `server.cpp` | Accepts clients, runs background work, shuts down cleanly |
| `snapshot_file.cpp` | Saves and loads the data file |

**Why one mutex and not a read/write lock?** `GET` moves a key to the front of the LRU list, so even reads change shared data.

**Why refuse clients when the pool is full?** Each client keeps one worker busy. A queued client would wait with no reply, so it gets `ERR too many clients` instead.

**Why write a temporary file first?** The snapshot is written to a new file and then renamed over the old one. If the program crashes while saving, the old snapshot is still there.

## Tests

```bash
make test           # 25 tests
make test-memory    # same tests with AddressSanitizer and UBSan
make test-threads   # same tests with ThreadSanitizer
```

The tests cover LRU order (including 20,000 random operations compared with a simple model), expiry, damaged data files, bad input, split TCP packets, 50 clients at once and restarts.

## Load test

```bash
./build/miniredis-load-test 6380 50 10000
```

50 clients, 500,000 requests per run, 80% GET and 20% SET, with server and clients on the same Apple M3 laptop:

| Run | Requests/s | p50 latency | p99 latency |
|---|---|---|---|
| 1 | 111,051 | 0.448 ms | 0.607 ms |
| 2 | 112,577 | 0.447 ms | 0.530 ms |
| 3 | 82,277 | 0.583 ms | 1.135 ms |

There were no errors. These numbers do not include real network delay.

## Limitations

- It uses its own simple text protocol, so normal Redis clients cannot connect.
- There is no password or encryption, so it accepts connections only from the same computer.
- One thread per client is simple but would not scale to thousands of clients. An event loop (`kqueue` or `epoll`) would.
- A crash can lose changes made since the last snapshot, up to about 30 seconds.
- Cleaning up expired keys scans every key once per second while holding the lock.
- Values are text on a single line, and a command can be at most 8,192 bytes.
