#!/usr/bin/env python3
"""End-to-end test for socks_cli: SOCKS5 -> Echo proxy -> Echo relay -> TCP echo.

Uses only the Python standard library.  Starts a tiny TCP echo server plus
the two roles of socks_cli, then drives the proxy with raw SOCKS5 messages
and checks byte-exact round trips for repetitive, random, and large data.
Malformed handshakes and error REP codes are covered too.
"""

import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(os.path.dirname(HERE), "socks_cli")
HOST = "127.0.0.1"


# ------------------------------------------------------------------ helpers

def recv_exact(sock, n):
    out = b""
    while len(out) < n:
        part = sock.recv(n - len(out))
        if not part:
            raise EOFError("peer closed after %d/%d bytes" % (len(out), n))
        out += part
    return out


def recv_all(sock, timeout=20.0):
    sock.settimeout(timeout)
    chunks = []
    while True:
        try:
            part = sock.recv(65536)
        except socket.timeout:
            raise AssertionError("timed out waiting for payload")
        if not part:
            break
        chunks.append(part)
    return b"".join(chunks)


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind((HOST, 0))
    port = s.getsockname()[1]
    s.close()
    return port


def wait_listening(port, timeout=8.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            s = socket.create_connection((HOST, port), timeout=0.2)
            s.close()
            return True
        except OSError:
            time.sleep(0.05)
    return False


class EchoServer:
    """Minimal TCP echo server: echoes until EOF, then half-closes."""

    def __init__(self, host=HOST):
        family = socket.AF_INET6 if ":" in host else socket.AF_INET
        self.sock = socket.socket(family, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind((host, 0))
        self.sock.listen(16)
        self.sock.settimeout(0.2)
        self.port = self.sock.getsockname()[1]
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self._accept_loop, daemon=True)
        self.thread.start()

    def _accept_loop(self):
        while not self.stop.is_set():
            try:
                conn, _ = self.sock.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            threading.Thread(target=self._echo, args=(conn,), daemon=True).start()

    @staticmethod
    def _echo(conn):
        try:
            while True:
                data = conn.recv(65536)
                if not data:
                    break
                conn.sendall(data)
            conn.shutdown(socket.SHUT_WR)
        except OSError:
            pass
        finally:
            conn.close()

    def close(self):
        self.stop.set()
        self.sock.close()


class Runner:
    def __init__(self):
        self.passed = 0
        self.failed = 0
        self.skipped = 0

    def run(self, name, func):
        try:
            func()
        except AssertionError as exc:
            self.failed += 1
            print("FAIL %-34s %s" % (name, exc))
            return
        except Exception as exc:
            self.failed += 1
            print("FAIL %-34s %r" % (name, exc))
            traceback.print_exc()
            return
        self.passed += 1
        print("PASS %s" % name)

    def skip(self, name, reason):
        self.skipped += 1
        print("SKIP %-34s %s" % (name, reason))


# --------------------------------------------------------- SOCKS5 client

def socks_open(proxy_port, atyp_and_addr, dest_port, methods=b"\x00",
               credentials=None, timeout=15.0):
    """Do greeting (and optional auth) + CONNECT; return the live socket."""
    sock = socket.create_connection((HOST, proxy_port), timeout=timeout)
    sock.settimeout(timeout)
    sock.sendall(b"\x05" + bytes([len(methods)]) + methods)
    ver, method = recv_exact(sock, 2)
    assert ver == 5, "bad greeting version %d" % ver
    assert method in methods, "server selected unavailable method %d" % method

    if method == 2:
        assert credentials is not None, "unexpected USERNAME/PASSWORD request"
        user, passwd = credentials
        msg = (b"\x01" + bytes([len(user)]) + user +
               bytes([len(passwd)]) + passwd)
        sock.sendall(msg)
        assert recv_exact(sock, 2) == b"\x01\x00", "auth rejected"

    sock.sendall(b"\x05\x01\x00" + atyp_and_addr +
                 struct.pack("!H", dest_port))
    reply = recv_exact(sock, 10)
    assert reply[0] == 5 and reply[2] == 0, "bad reply header: %r" % reply
    return sock, reply[1]


def ipv4_target(port):
    return b"\x01" + socket.inet_aton(HOST), port


def domain_target(name, port):
    raw = name.encode("ascii")
    assert len(raw) <= 255
    return b"\x03" + bytes([len(raw)]) + raw, port


def roundtrip(proxy_port, payload, target_fn, label, methods=b"\x00",
              credentials=None):
    addr, port = target_fn()
    sock, rep = socks_open(proxy_port, addr, port, methods, credentials)
    try:
        assert rep == 0, "%s: CONNECT REP=0x%02x" % (label, rep)
        sock.sendall(payload)
        sock.shutdown(socket.SHUT_WR)
        got = recv_all(sock)
        assert got == payload, "%s: %d bytes sent, %d received, mismatch" % (
            label, len(payload), len(got))
    finally:
        sock.close()


# ---------------------------------------------------------------- main

def main():
    if not os.path.isfile(BIN):
        print("missing binary: %s (build it first)" % BIN, file=sys.stderr)
        return 2

    runner = Runner()
    with tempfile.TemporaryDirectory(prefix="socks-echo-") as td:
        logs = []
        procs = []
        servers = []

        def start(role_args, label):
            log_path = os.path.join(td, label + ".log")
            log = open(log_path, "wb")
            logs.append(log)
            proc = subprocess.Popen([BIN] + role_args, stdout=log,
                                    stderr=subprocess.STDOUT)
            procs.append(proc)
            return proc, log_path

        try:
            echo4 = EchoServer(HOST)
            servers.append(echo4)

            relay_port = free_port()
            proxy_port = free_port()
            auth_proxy_port = free_port()

            start(["--relay", "--listen", HOST, "--port", str(relay_port)],
                  "relay")
            start(["--listen", HOST, "--port", str(proxy_port),
                   "--relay-host", HOST, "--relay-port", str(relay_port)],
                  "proxy")
            start(["--listen", HOST, "--port", str(auth_proxy_port),
                   "--relay-host", HOST, "--relay-port", str(relay_port),
                   "--user", "testuser", "--pass", "testpass"],
                  "auth_proxy")

            for port, label in ((relay_port, "relay"), (proxy_port, "proxy"),
                                (auth_proxy_port, "auth proxy")):
                if not wait_listening(port):
                    print("FATAL: %s did not listen on port %d" % (label, port))
                    for p in procs:
                        p.terminate()
                    for path in [l.name for l in logs]:
                        print("--- %s ---" % path)
                        print(open(path, errors="replace").read())
                    return 1

            def t4():
                return ipv4_target(echo4.port)

            def tdomain():
                return domain_target("localhost", echo4.port)

            runner.run("small ASCII / IPv4",
                       lambda: roundtrip(proxy_port, b"hello echo world\n",
                                         t4, "small"))

            runner.run("repetitive 8 KiB",
                       lambda: roundtrip(proxy_port, b"A" * 8192, t4,
                                         "repetitive"))

            runner.run("repeating pattern 32 KiB",
                       lambda: roundtrip(proxy_port, (b"abc123\x00\xff" * 4096),
                                         t4, "pattern"))

            rnd = os.urandom(65536)
            runner.run("random 64 KiB",
                       lambda: roundtrip(proxy_port, rnd, t4, "random"))

            big = (b"The quick brown fox jumps over the lazy dog.\n" * 6000)
            runner.run("large 264 KiB",
                       lambda: roundtrip(proxy_port, big, t4, "large"))

            runner.run("empty payload",
                       lambda: roundtrip(proxy_port, b"", t4, "empty"))

            runner.run("all byte values",
                       lambda: roundtrip(proxy_port, bytes(range(256)) * 64,
                                         t4, "bytes"))

            runner.run("domain name ATYP",
                       lambda: roundtrip(proxy_port, b"domain round trip" * 100,
                                         tdomain, "domain"))

            runner.run("USERNAME/PASSWORD auth",
                       lambda: roundtrip(proxy_port, b"auth ok" * 200, t4,
                                         "userpass", methods=b"\x02",
                                         credentials=(b"user", b"pass")))

            runner.run("auth required: good creds",
                       lambda: roundtrip(auth_proxy_port, b"credential check",
                                         t4, "auth-good", methods=b"\x02",
                                         credentials=(b"testuser", b"testpass")))

            # Explicit malformed / negative cases ------------------------

            def expect_no_methods(greeting):
                sock = socket.create_connection((HOST, proxy_port), timeout=5)
                sock.settimeout(5)
                try:
                    sock.sendall(greeting)
                    reply = recv_exact(sock, 2)
                    assert reply == b"\x05\xff", "got %r instead of 0xFF" % reply
                except EOFError:
                    raise AssertionError("server closed without 0xFF reply")
                finally:
                    sock.close()

            runner.run("bad SOCKS version",
                       lambda: expect_no_methods(b"\x04\x01\x00"))
            runner.run("zero methods",
                       lambda: expect_no_methods(b"\x05\x00"))
            runner.run("no supported methods",
                       lambda: expect_no_methods(b"\x05\x01\x80"))

            def truncated_greeting():
                sock = socket.create_connection((HOST, proxy_port), timeout=5)
                sock.settimeout(5)
                try:
                    sock.sendall(b"\x05\x03\x00")  # claims 3 methods, sends 1
                    sock.shutdown(socket.SHUT_WR)
                    try:
                        data = recv_all(sock, timeout=5)
                    except (ConnectionResetError, OSError):
                        data = b""
                    assert data in (b"", b"\x05\xff"), \
                        "unexpected response %r" % data
                finally:
                    sock.close()

            runner.run("truncated greeting", truncated_greeting)

            def bad_request(rep_want, request_tail):
                sock = socket.create_connection((HOST, proxy_port), timeout=5)
                sock.settimeout(5)
                try:
                    sock.sendall(b"\x05\x01\x00")
                    assert recv_exact(sock, 2) == b"\x05\x00"
                    sock.sendall(request_tail)
                    reply = recv_exact(sock, 10)
                    assert reply[1] == rep_want, \
                        "REP=0x%02x, wanted 0x%02x" % (reply[1], rep_want)
                finally:
                    sock.close()

            runner.run("unsupported ATYP -> REP 0x08",
                       lambda: bad_request(0x08, b"\x05\x01\x00\x09\x00"))
            runner.run("unsupported CMD -> REP 0x07",
                       lambda: bad_request(0x07, b"\x05\x02\x00\x01" +
                                           socket.inet_aton(HOST) +
                                           struct.pack("!H", echo4.port)))

            def refused():
                unused = free_port()
                sock = socket.create_connection((HOST, proxy_port), timeout=5)
                sock.settimeout(5)
                try:
                    sock.sendall(b"\x05\x01\x00")
                    assert recv_exact(sock, 2) == b"\x05\x00"
                    sock.sendall(b"\x05\x01\x00\x01" + socket.inet_aton(HOST) +
                                 struct.pack("!H", unused))
                    reply = recv_exact(sock, 10)
                    assert reply[1] == 0x05, \
                        "REP=0x%02x, wanted connection refused" % reply[1]
                finally:
                    sock.close()

            runner.run("closed target -> REP 0x05", refused)

            # Wrong credentials against the auth-required proxy.
            def wrong_creds():
                sock = socket.create_connection((HOST, auth_proxy_port),
                                                timeout=5)
                sock.settimeout(5)
                try:
                    sock.sendall(b"\x05\x01\x02")
                    assert recv_exact(sock, 2) == b"\x05\x02"
                    sock.sendall(b"\x01\x08testuser\x04wrong")
                    assert recv_exact(sock, 2) == b"\x01\x01"
                finally:
                    sock.close()

            runner.run("auth required: bad creds", wrong_creds)

            # Server must still be healthy after all the malformed input.
            runner.run("still healthy after errors",
                       lambda: roundtrip(proxy_port, b"still alive", t4,
                                         "post-errors"))

            # IPv6 is optional on some hosts.
            try:
                echo6 = EchoServer("::1")
                servers.append(echo6)
                def t6():
                    return (b"\x04" + socket.inet_pton(socket.AF_INET6, "::1"),
                            echo6.port)
                runner.run("IPv6 ATYP",
                           lambda: roundtrip(proxy_port, b"ipv6 round trip" * 40,
                                             t6, "ipv6"))
            except OSError as exc:
                runner.skip("IPv6 ATYP", "no IPv6 loopback: %s" % exc)

        finally:
            for proc in procs:
                try:
                    proc.terminate()
                except OSError:
                    pass
            for proc in procs:
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
            for server in servers:
                server.close()
            for log in logs:
                log.close()

        print("\nSummary: %d passed, %d failed, %d skipped" %
              (runner.passed, runner.failed, runner.skipped))
        return 0 if runner.failed == 0 else 1


if __name__ == "__main__":
    # Optional: python3 socks_test.py --binary /path/to/socks_cli
    if len(sys.argv) == 3 and sys.argv[1] == "--binary":
        BIN = os.path.abspath(sys.argv[2])
    sys.exit(main())
