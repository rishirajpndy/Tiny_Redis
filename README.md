# tinyredis — a minimal Redis-compatible server in C++

A single-file, Redis-compatible key/value server written in C++ using the
RESP protocol and Winsock2 on Windows. It follows Redis's single-threaded,
event-loop style (`select()` multiplexing) and an in-memory store with optional
TTL/expiry.

## Files

| File | Purpose |
|------|---------|
| `tinyredis.cpp` | The server implementation (single source file) |
| `build.bat` | Build script (sets up the MSVC environment and compiles) |
| `tinyredis.exe` | Compiled binary |
| `test_client.py` | Python RESP client used to verify the server |
| `test_expiry.py` | Verifies TTL key eviction |

## Build

Requires Microsoft Visual Studio (MSVC `cl.exe`). The build script locates the
VC toolset automatically:

```cmd
build.bat
```

This produces `tinyredis.exe`. It links against `ws2_32.lib` (Winsock2).

Manual equivalent:

```cmd
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
cl.exe tinyredis.cpp /EHsc /link ws2_32.lib /Fe:tinyredis.exe
```

## Run

```cmd
tinyredis.exe
```

The server listens on `127.0.0.1:6379`. Test it with `redis-cli` (if installed)
or the included Python client:

```cmd
tinyredis.exe &
python test_client.py
python test_expiry.py   # verifies TTL eviction
```

## Supported commands

| Command | Behavior |
|---------|----------|
| `PING [msg]` | `PONG` (or echoes `msg`) |
| `ECHO msg` | Returns `msg` |
| `SET key value [EX seconds]` | Sets a key, optional expiry in seconds |
| `GET key` | Returns value, or null if missing/expired |
| `DEL key [key ...]` | Deletes keys, returns count removed |
| `EXISTS key [key ...]` | Returns count of existing (non-expired) keys |
| `EXPIRE key seconds` | Sets a TTL on an existing key (`1`/`0`) |
| `TTL key` | Seconds remaining (`-1` no expiry, `-2` missing) |
| `INCR key` | Increments an integer value, returns new value |
| `TYPE key` | `string` / `none` |
| `KEYS [pattern]` | Lists keys (`*` = all, substring match otherwise) |
| `FLUSHALL` | Clears the entire store |
| `INFO` | Server info bulk string |
| `QUIT` | Closes the connection |

The server accepts both RESP array requests (what `redis-cli` sends) and
inline space-separated commands (e.g. `PING\r\n` over netcat/telnet), and can
handle many concurrent clients through one `select()` event loop.

## Example (redis-cli)

```sh
redis-cli -p 6379 PING
# PONG

redis-cli -p 6379 SET mykey "hello" EX 10
# OK

redis-cli -p 6379 GET mykey
# "hello"

redis-cli -p 6379 INCR counter
# (integer) 1

redis-cli -p 6379 TTL mykey
# (integer) 10
```

## Notes / limitations

- Single data type (strings) only — no lists, sets, hashes, or sorted sets.
- No persistence (no RDB/AOF), no replication, no pub/sub.
- Keys expire lazily (checked on access); no active expiration cycle.
- Windows-only build (Winsock2). Porting to Linux/Unix means swapping
  `winsock2.h`/`select` for `sys/socket.h`/`select` and `closesocket` for
  `close`.

## License

Educational / personal use. Not a production Redis replacement.
