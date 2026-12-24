#!/usr/bin/env python3
import socket, time

HOST, PORT = "127.0.0.1", 6379


def resp_array(args):
    out = ["*%d\r\n" % len(args)]
    for a in args:
        b = a.encode() if isinstance(a, str) else a
        s = b.decode() if isinstance(b, bytes) else b
        out.append("$%d\r\n%s\r\n" % (len(s), s))
    return "".join(out)


def cmd(sock, args):
    sock.sendall(resp_array(args).encode())
    return sock.recv(4096).decode(errors="replace").strip()


s = socket.create_connection((HOST, PORT), timeout=5)
print("SET foo bar EX 1 ->", cmd(s, ["SET", "foo", "bar", "EX", "1"]))
print("TTL foo ->", cmd(s, ["TTL", "foo"]))
print("GET foo (before expiry) ->", cmd(s, ["GET", "foo"]))
time.sleep(1.5)
print("GET foo (after 1.5s, should be null) ->", cmd(s, ["GET", "foo"]))
s.close()
