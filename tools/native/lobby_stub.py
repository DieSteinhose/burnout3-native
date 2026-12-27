#!/usr/bin/env python3
"""lobby_stub.py <port> <log> [announce delay s] [list delay s]: a stand-in for the public game list (b3-lobby's /v1 API) for the
online checks, on 127.0.0.1 only. It keeps the entries by key, takes one announce or withdraw in 10 s an address
(429 and Retry-After past that, as the list does), and can hold its answer to an announce for a while (the entry
listed at once): a copy leaving ONLINE with its announce under way; and its answer to a game's list fetch (a list that
answers late -- the bare /v1/games, the checks' own readiness ask, at once). No signature is checked. Each request is a line
in <log>; GET /v1/games lists the entries."""
import json
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT, LOG = int(sys.argv[1]), sys.argv[2]
DELAY = float(sys.argv[3]) if len(sys.argv) > 3 else 0.0
LIST_DELAY = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0
games, last, lock = {}, {}, threading.Lock()


def note(text):
    with lock, open(LOG, "a") as f:
        f.write("%.1f %s\n" % (time.time(), text))


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def answer(self, status, body, headers=()):
        data = json.dumps(body, separators=(",", ":")).encode()   # (as the list writes it: "listed":true)
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        for k, v in headers:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        with lock:
            listed = [dict(g, ip="81.2.69.160") for g in games.values()]
        note("list %d" % len(listed))
        if LIST_DELAY and "?" in self.path:
            time.sleep(LIST_DELAY)
        self.answer(200, {"games": listed})

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
        what, pub, now = self.path.rsplit("/", 1)[-1], body.get("pub", ""), time.time()
        with lock:
            soon = now - last.get(self.client_address[0], 0) < 10
            if not soon:
                last[self.client_address[0]] = now
        if soon:
            note("%s %s refused (too soon)" % (what, pub[:8]))
            return self.answer(429, {"error": "rate", "retry_after": 10}, [("Retry-After", "10")])
        with lock:
            if what == "announce":
                games[pub] = {k: body.get(k) for k in ("port", "players", "max", "joinable", "name", "number", "pub")}
            elif what == "withdraw":
                games.pop(pub, None)
            left = len(games)
        note("%s %s ok (%d listed)" % (what, pub[:8], left))
        if what == "announce" and DELAY:
            time.sleep(DELAY)
        self.answer(200, {"listed": True, "reannounce": 60} if what == "announce" else {"ok": True})


ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()
