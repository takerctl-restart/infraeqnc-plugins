"""Serve site/ locally with the headers from site/_headers, to check the CSP before deploying.

    python tools/serve_with_headers.py [port]
"""
import functools
import http.server
import pathlib
import sys

site = pathlib.Path(__file__).resolve().parent.parent / "site"
headers = [
    tuple(part.strip() for part in line.split(":", 1))
    for line in (site / "_headers").read_text(encoding="utf-8").splitlines()
    if line.startswith("  ") and ":" in line
]


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        for name, value in headers:
            self.send_header(name, value)
        super().end_headers()


port = int(sys.argv[1]) if len(sys.argv) > 1 else 8743
http.server.ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Handler, directory=str(site))).serve_forever()
