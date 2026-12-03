#!/usr/bin/env python3
"""Preview the web/ dashboard against a real board, without rebuilding firmware.

    python3 tools/preview.py --board 192.168.1.106 [--port 8080] [--bind 127.0.0.1]

Serves the page assembled from web/ (the same assembly gen_index_html.py does, with the
build guards of a default ESP-S3 build applied) at http://<bind>:<port>/ and forwards every
other request (/api/..., /metrics, /setup/..., ...) to the board. The session cookie, CSRF
token and same-origin headers are carried over, so logging in and saving settings work
exactly as on the board. The page is re-assembled on every load: edit web/, then reload.
"""
import argparse
import http.client
import http.server
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_index_html as gen  # noqa: E402

WEB = os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, "web")
# Build macros of a default ESP32-S3 Wi-Fi image (main/CMakeLists.txt); SBC profile off.
DEFINES = {"POCKETDIAL_MULTICAST_PAGING": 1, "POCKETDIAL_HAS_WIFI": 1}
HOP = {"connection", "keep-alive", "transfer-encoding", "te", "trailer", "upgrade",
       "proxy-authorization", "proxy-authenticate", "content-length", "content-encoding"}


def clause_on(clause):
    name, value, unless = clause
    if unless is gen.ONLY:
        return name in DEFINES
    if unless:
        return name not in DEFINES
    return name in DEFINES and (DEFINES[name] != 0 if value else True)


def build_page():
    segs = gen.assemble_segments(WEB)
    return b"".join(b for g, b in segs if g is None or all(clause_on(c) for c in g))


class Handler(http.server.BaseHTTPRequestHandler):
    board = None
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        sys.stderr.write("[preview] " + (fmt % args) + "\n")

    def board_req(self, method, path, body=None, extra=None):
        conn = http.client.HTTPConnection(self.board, 80, timeout=30)
        headers = {k: v for k, v in self.headers.items() if k.lower() not in HOP and k.lower() != "host"}
        headers["Host"] = self.board
        headers["Accept-Encoding"] = "identity"
        for h in ("Origin", "Referer"):
            if h in headers:
                headers[h] = re.sub(r"^https?://[^/]+", "http://" + self.board, headers[h])
        headers.update(extra or {})
        conn.request(method, path, body=body, headers=headers)
        resp = conn.getresponse()
        data = resp.read()
        conn.close()
        return resp, data

    def send_page(self):
        try:
            page = build_page()
        except gen.GenError as e:
            self.send_error(500, "gen_index_html: %s" % e)
            return
        token = ""
        if "pd_session=" in (self.headers.get("Cookie") or ""):
            try:   # the board renders this session's token into its own page; borrow it
                _, html = self.board_req("GET", "/")
                m = re.search(rb'PD_CSRF="([^"]*)"', html)
                token = m.group(1).decode() if m else ""
            except OSError:
                pass
        page = page.replace(gen.MARKER, token.encode())
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(page)))
        self.end_headers()
        self.wfile.write(page)

    def proxy(self):
        n = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(n) if n else None
        try:
            resp, data = self.board_req(self.command, self.path, body)
        except OSError as e:
            self.send_error(502, "board %s unreachable: %s" % (self.board, e))
            return
        self.send_response(resp.status, resp.reason)
        for k, v in resp.getheaders():
            if k.lower() not in HOP:
                self.send_header(k, v)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(data)

    def handle_any(self):
        if self.command == "GET" and self.path.split("?")[0] in ("/", "/index.html"):
            self.send_page()
        else:
            self.proxy()

    do_GET = do_POST = do_PUT = do_DELETE = do_HEAD = handle_any


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("--board", required=True, help="board IP or hostname")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--bind", default="127.0.0.1")
    a = ap.parse_args()
    Handler.board = a.board
    build_page()   # fail fast on a broken web/ tree
    print("preview: http://%s:%d/  ->  board %s" % (a.bind, a.port, a.board))
    http.server.ThreadingHTTPServer((a.bind, a.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
