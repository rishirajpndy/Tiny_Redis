#!/usr/bin/env python3
"""Minimal RESP client to test tinyredis."""
import socket
import sys

HOST, PORT = "127.0.0.1", 6379


def resp_array(args):
    """Encode a list of strings as a RESP array of bulk strings."""
    out = ["*%d\r\n" % len(args)]
    for a in args:
        b = a.encode() if isinstance(a, str) else a
        out.append("$%d\r\n" % len(b))
        out.append(b.decode() if isinstance(b, bytes) else b)
        out.append("\r\n")
    return "".join(out)


def send_recv(sock, data):
    sock.sendall(data.encode())
    return sock.recv(4096).decode(errors="replace")


def main():
    s = socket.create_connection((HOST, PORT), timeout=5)

    tests = [
        (["PING"], "+PONG"),
        (["ECHO", "hello world"], "$11\r\nhello world\r\n"),
        (["SET", "foo", "bar"], "+OK"),
        (["SET", "bar", "baz"], "+OK"),
        (["GET", "foo"], "$3\r\nbar\r\n"),
        (["SET", "counter", "5"], "+OK"),
        (["INCR", "counter"], ":6"),
        (["GET", "counter"], "$1\r\n6\r\n"),
        (["EXPIRE", "foo", "2"], ":1"),
        (["TTL", "foo"], ":2"),  # approx; may be 1 or 2 depending on timing
        (["EXISTS", "foo", "bar", "nope"], ":2"),
        (["TYPE", "foo"], "+string"),
        (["TYPE", "missing"], "+none"),
        (["DEL", "foo"], ":1"),
        (["GET", "foo"], "$-1"),  # expired/deleted -> null
        (["FLUSHALL"], "+OK"),
        (["KEYS", "*"], "*0"),
    ]

    passed = failed = 0
    for cmd, expected in tests:
        raw = resp_array(cmd)
        try:
            resp = send_recv(s, raw)
        except Exception as e:
            print(f"FAIL {cmd}: connection error {e}")
            failed += 1
            continue
        got = resp.strip()
        exp = expected.strip()
        ok = got == exp
        # TTL is timing-dependent; accept 0,1,2
        if cmd[0] == "TTL":
            ok = got in (":0", ":1", ":2")
        status = "PASS" if ok else "FAIL"
        if ok:
            passed += 1
        else:
            failed += 1
        print(f"[{status}] {cmd}")
        if not ok:
            print(f"      expected: {exp!r}")
            print(f"      got:      {got!r}")

    # Inline command test (telnet-style)
    s.sendall(b"PING\r\n")
    inline_resp = s.recv(4096).decode(errors="replace").strip()
    ok = inline_resp == "+PONG"
    print(f"[{'PASS' if ok else 'FAIL'}] inline PING (got {inline_resp!r})")
    if not ok:
        failed += 1
    else:
        passed += 1

    s.sendall(b"QUIT\r\n")
    s.close()
    print(f"\n{passed} passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
