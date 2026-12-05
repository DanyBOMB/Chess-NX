import http.server
import subprocess
import sys
import tempfile
import threading


class MockLichessHandler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, _format, *_args):
        return

    def _respond(self, status, body=b""):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        if body:
            self.wfile.write(body)

    def do_GET(self):
        if self.path != "/api/account":
            self._respond(404)
            return
        token = self.headers.get("Authorization", "")
        statuses = {
            "Bearer valid-test-token": (200, b'{"username":"TestUser"}'),
            "Bearer invalid-test-token": (401, b'{"error":"unauthorized"}'),
            "Bearer scope-test-token": (403, b'{"error":"forbidden"}'),
            "Bearer rate-test-token": (429, b'{"error":"rate limited"}'),
        }
        status, body = statuses.get(token, (401, b'{"error":"unauthorized"}'))
        self._respond(status, body)

    def do_DELETE(self):
        if self.path == "/api/token":
            self._respond(204)
        else:
            self._respond(404)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Expected the token test executable path")
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0),
                                             MockLichessHandler)
    server.daemon_threads = True
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        with tempfile.TemporaryDirectory(prefix="chessnx-token-tests-") as path:
            root = "http://127.0.0.1:%d" % server.server_port
            result = subprocess.run(
                [sys.argv[1], root, str(path)],
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=60,
            )
            if result.returncode != 0:
                print(result.stdout, end="")
                raise SystemExit(result.returncode)
            print(result.stdout, end="")
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=3)


if __name__ == "__main__":
    main()
