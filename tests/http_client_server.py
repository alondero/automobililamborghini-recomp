"""Serve local replies to the texture pack test, so that it can check the real HTTP client.

    python tests/http_client_server.py <lambo_texture_pack_tests> [launcher...]
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import subprocess
import sys
import threading

BODY = b"x" * 1_000_000
finished = threading.Event()


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, body, length=None):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body) if length is None else length))
        self.end_headers()
        self.wfile.write(body)
        self.wfile.flush()

    def do_GET(self):
        try:
            if self.path == "/file":
                self.reply(200, BODY)
            elif self.path == "/redirect":
                self.send_response(302)
                self.send_header("Location", "/file")
                self.send_header("Content-Length", "0")
                self.end_headers()
            elif self.path.startswith("/status/"):
                self.reply(int(self.path.rsplit("/", 1)[1]), b"error page " * 1000)
            elif self.path == "/halfway":
                self.reply(200, BODY[:1000], len(BODY))
                finished.wait(60)
            elif self.path == "/silent":
                finished.wait(60)
        except OSError:
            pass  # The client gave up, which is what some checks want.

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        self.reply(200, self.headers["Content-Type"].encode() + b" " + body)

    def log_message(self, *_):
        pass


def main():
    program, *launcher = sys.argv[1:]
    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    environment = {name: value for name, value in os.environ.items() if not name.lower().endswith("_proxy")}
    try:
        return subprocess.run([*launcher, str(Path(program).resolve()), "--http",
                               f"http://127.0.0.1:{server.server_port}"], env=environment, timeout=120).returncode
    finally:
        finished.set()


if __name__ == "__main__":
    sys.exit(main())
