"""Run a one-use, loopback-only origin with an ephemeral self-signed certificate."""
from collections import Counter
import http.server
import pathlib
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib


def chunk(tag, payload):
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag + payload))


png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0))
       + chunk(b"IDAT", zlib.compress(b"\x00\x01\x02\x03")) + chunk(b"IEND", b""))
counts = Counter()


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def handle(self):
        try:
            super().handle()
        except (ConnectionResetError, BrokenPipeError):
            # A failed TLS validation or an explicit cancellation can close the socket.
            pass

    def do_GET(self):
        counts[self.path] += 1
        status, body = 200, png
        if self.path == "/slow":
            (root / "started").touch()
            time.sleep(4)
        elif self.path == "/redirect":
            status = 302
        elif self.path == "/failure":
            status = 503
        elif self.path == "/oversize":
            body = b"x" * 2048
        elif self.path == "/text":
            body = b"text"
        self.send_response(status)
        if status == 302:
            self.send_header("Location", "/must-not-follow")
        # No Content-Length for /oversize. The receiver has to count bytes.
        if self.path != "/oversize":
            self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        try:
            self.wfile.write(body)
        except OSError:
            pass


if len(sys.argv) != 3 or sys.argv[2] not in ("manual", "async"):
    raise SystemExit("usage: python3 local_https.py executable {async|manual}")

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1",
                    "-keyout", str(root / "key.pem"), "-out", str(root / "cert.pem")],
                   check=True, stderr=subprocess.DEVNULL)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(root / "cert.pem", root / "key.pem")
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            result = subprocess.run([sys.argv[1], str(server.server_port), tmp, sys.argv[2]], timeout=35)
        finally:
            server.shutdown()
            thread.join()
    print("Observed GET requests", dict(counts))
    result.check_returncode()
    expected = Counter({"/image?v=1": 1, "/redirect": 1, "/failure": 1, "/oversize": 2, "/text": 1, "/slow": 1})
    if counts != expected:
        raise SystemExit("Unexpected HTTP traffic")
    print("PASS  Exact loopback path counts")
