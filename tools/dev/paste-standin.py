# SPDX-License-Identifier: GPL-3.0-only
# A local stand-in for the paste service logs are uploaded to, so hidden runs never send a log to
# the real one. It answers the way mclo.gs does and keeps every log it was sent, so a run can check
# what would have left the PC.
#
#   python tools\dev\paste-standin.py --port 8791 --keep C:\temp\pasted
#
# Point a fixture at it with PastebinType=3 and PastebinCustomAPIBase=http://127.0.0.1:<port>
# (crash-fixture.py does). It listens on 127.0.0.1 only.
#
# POST /_control takes { "fail": true } to answer the next uploads with an error, { "fail": false } to stop.

import argparse
import json
import os
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs


class State:
    def __init__(self, keep):
        self.keep = keep
        self.fail = False
        self.count = 0
        self.lock = threading.Lock()


def handler_for(state, port):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            print("%s %s" % (self.command, self.path), flush=True)

        def reply(self, code, body):
            data = json.dumps(body).encode()
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_POST(self):
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length)
            if self.path == "/_control":
                state.fail = bool(json.loads(raw or b"{}").get("fail"))
                self.reply(200, {"fail": state.fail})
                return
            if self.path != "/1/log":
                self.reply(404, {"success": False, "error": "Not found"})
                return
            content = parse_qs(raw.decode("utf-8"), keep_blank_values=True).get("content", [""])[0]
            if state.fail:
                self.reply(200, {"success": False, "error": "The stand-in was told to refuse this one."})
                return
            with state.lock:
                state.count += 1
                name = "log-%03d" % state.count
            os.makedirs(state.keep, exist_ok=True)
            with open(os.path.join(state.keep, name + ".txt"), "w", encoding="utf-8", newline="\n") as f:
                f.write(content)
            self.reply(200, {"success": True, "id": name, "url": "http://127.0.0.1:%d/%s" % (port, name),
                             "raw": "http://127.0.0.1:%d/raw/%s" % (port, name)})

        def do_GET(self):
            if self.path == "/_seen":
                self.reply(200, {"count": state.count, "at": time.time()})
                return
            self.reply(404, {"success": False})

    return Handler


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=8791)
    parser.add_argument("--keep", required=True)
    args = parser.parse_args()
    state = State(args.keep)
    server = ThreadingHTTPServer(("127.0.0.1", args.port), handler_for(state, args.port))
    print("paste stand-in on 127.0.0.1:%d" % args.port, flush=True)
    server.serve_forever()
