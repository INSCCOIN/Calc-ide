#!/usr/bin/env python3
"""A tiny MQTT 3.1.1 broker for the tests: CONNECT, PUBLISH (QoS 0),
SUBSCRIBE, PINGREQ, DISCONNECT. Retained messages are kept and sent to
new subscribers. Topic filters support + and #."""
import socket
import threading


def read_len(conn):
    n, mul = 0, 1
    for _ in range(4):
        b = conn.recv(1)
        if not b:
            raise EOFError
        n += (b[0] & 127) * mul
        mul *= 128
        if not b[0] & 128:
            break
    return n


def read_exact(conn, n):
    data = b""
    while len(data) < n:
        c = conn.recv(n - len(data))
        if not c:
            raise EOFError
        data += c
    return data


def enc_len(n):
    out = b""
    while True:
        b = n % 128
        n //= 128
        out += bytes([b | (128 if n else 0)])
        if not n:
            return out


def matches(filt, topic):
    f, t = filt.split("/"), topic.split("/")
    for i, part in enumerate(f):
        if part == "#":
            return True
        if i >= len(t) or (part != "+" and part != t[i]):
            return False
    return len(f) == len(t)


class Broker:
    def __init__(self, port):
        self.subs = []          # (conn, filter)
        self.retained = {}
        self.log = []           # (client id, user, topic, payload)
        self.lock = threading.Lock()
        s = socket.socket()
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("127.0.0.1", port))
        s.listen(8)
        self.sock = s
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            c, _ = self.sock.accept()
            threading.Thread(target=self.client, args=(c,), daemon=True).start()

    def publish(self, topic, payload):
        pkt = struct_str(topic) + payload
        with self.lock:
            targets = [c for c, f in self.subs if matches(f, topic)]
        for c in targets:
            try:
                c.sendall(b"\x30" + enc_len(len(pkt)) + pkt)
            except OSError:
                pass

    def client(self, conn):
        cid = user = ""
        try:
            while True:
                h = read_exact(conn, 1)[0]
                body = read_exact(conn, read_len(conn))
                kind = h & 0xF0
                if kind == 0x10:
                    flags = body[7]
                    p = 10
                    ln = body[p] * 256 + body[p + 1]; cid = body[p + 2:p + 2 + ln].decode(); p += 2 + ln
                    if flags & 0x80:
                        ln = body[p] * 256 + body[p + 1]; user = body[p + 2:p + 2 + ln].decode(); p += 2 + ln
                    rc = 5 if user == "bad" else 0
                    conn.sendall(bytes([0x20, 2, 0, rc]))
                elif kind == 0x30:
                    ln = body[0] * 256 + body[1]
                    topic = body[2:2 + ln].decode()
                    payload = body[2 + ln:]
                    self.log.append((cid, user, topic, payload.decode("latin-1")))
                    if h & 1:
                        self.retained[topic] = payload
                    self.publish(topic, payload)
                elif kind == 0x80:
                    pid = body[:2]
                    p, codes = 2, b""
                    while p < len(body):
                        ln = body[p] * 256 + body[p + 1]
                        filt = body[p + 2:p + 2 + ln].decode()
                        p += 3 + ln
                        with self.lock:
                            self.subs.append((conn, filt))
                        codes += b"\x00"
                    conn.sendall(bytes([0x90, 2 + len(codes)]) + pid + codes)
                    for t, pl in list(self.retained.items()):
                        if any(matches(f, t) for c, f in self.subs if c is conn):
                            pkt = struct_str(t) + pl
                            conn.sendall(b"\x31" + enc_len(len(pkt)) + pkt)
                elif kind == 0xC0:
                    conn.sendall(b"\xd0\x00")
                elif kind == 0xE0:
                    break
        except (EOFError, OSError):
            pass
        with self.lock:
            self.subs = [(c, f) for c, f in self.subs if c is not conn]
        conn.close()


def struct_str(s):
    b = s.encode()
    return bytes([len(b) >> 8, len(b) & 255]) + b
