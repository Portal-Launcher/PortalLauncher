# SPDX-License-Identifier: GPL-3.0-only
# A local stand-in for the launcher's metadata server, as far as fetching Java
# goes, so a hidden run can download "Java" without asking the real servers.
#
#   python tools\dev\java-standin.py serve --fixture C:\temp\fx --port 8781
#
# Point the fixture at it with MetaURLOverride=http://127.0.0.1:8781/ in its
# portallauncher.cfg. Everything the fixture's own meta\index.json lists is
# served from the fixture's meta folder, so instances keep their game versions;
# the two Java lists (net.minecraft.java, net.adoptium.java) are made up here,
# each build a small zip with a release file and an empty bin\javaw.exe, the
# shape a real build has. Answers on 127.0.0.1 only.
#
#   --mojang 17,21   the versions the launcher's own list has (default 17,21)
#   --adoptium 8,11,17,21,25
#   --slow 300000    the zips trickle at this many bytes a second, to see the progress
#   --down           every answer is a 503, as if the server were out of reach
#
# POST /_control takes a JSON object that holds until the next one:
#   { "slow": bytes per second for the zips, "down": true (every answer is a 503),
#     "badZip": true (the zip has no bin folder), "badHash": true }

import argparse
import hashlib
import io
import json
import os
import threading
import time
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

STATE = {"slow": 0, "down": False, "badZip": False, "badHash": False}
LOCK = threading.Lock()


def build_zip(folder, major, version, bad=False):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(f"{folder}/release", f'IMPLEMENTOR="Stand-in"\nJAVA_VERSION="{version}"\nOS_NAME="Windows"\nOS_ARCH="amd64"\n')
        if not bad:
            z.writestr(f"{folder}/bin/javaw.exe", b"")
            z.writestr(f"{folder}/bin/java.exe", b"")
        # Some weight, so a slowed answer shows progress for a while.
        z.writestr(f"{folder}/lib/modules", b"stand-in module image " * 96000, compress_type=zipfile.ZIP_STORED)
    return data.getvalue()


class Catalog:
    def __init__(self, fixture, port, mojang, adoptium):
        self.fixture = fixture
        self.base = f"http://127.0.0.1:{port}"
        self.files = {}  # path -> bytes
        self.zips = {}   # name -> (good bytes, bytes with no bin folder)
        self.make("net.minecraft.java", "Java Runtimes", mojang, mojang_names=True)
        self.make("net.adoptium.java", "Java (Adoptium)", adoptium, mojang_names=False)
        self.index()

    def make(self, uid, name, majors, mojang_names):
        mojang = {8: "jre-legacy", 16: "java-runtime-alpha", 17: "java-runtime-gamma", 21: "java-runtime-delta", 25: "java-runtime-epsilon"}
        versions = []
        for major in majors:
            version = f"{major}.0.{4 + major % 5}" if major > 8 else "1.8.0_442"
            folder = mojang.get(major, f"java-runtime-{major}") if mojang_names else f"jdk-{version}+7-jre"
            zip_name = f"{uid}-{major}.zip"
            body = build_zip(folder, major, version)
            # Made once: a zip carries the time it was made, and its hash is in the list above.
            self.zips[zip_name] = (body, build_zip(folder, major, version, bad=True))
            runtime = {
                "name": folder,
                "runtimeOS": "windows-x64",
                "vendor": "mojang" if mojang_names else "eclipse",
                "packageType": "jre",
                "downloadType": "archive",
                "url": f"{self.base}/files/{zip_name}",
                "releaseTime": "2025-07-15T00:00:00+00:00",
                "checksum": {"type": "sha256", "hash": hashlib.sha256(body).hexdigest()},
                "version": {"major": major, "minor": 0, "security": 4 + major % 5, "build": 7, "name": version},
            }
            doc = {"formatVersion": 1, "uid": uid, "version": f"java{major}", "name": f"Java {major}",
                   "releaseTime": "2025-07-15T00:00:00+00:00", "type": "release", "runtimes": [runtime]}
            raw = json.dumps(doc, indent=2).encode()
            self.files[f"/{uid}/java{major}.json"] = raw
            versions.append({"version": f"java{major}", "releaseTime": "2025-07-15T00:00:00+00:00", "type": "release",
                             "sha256": hashlib.sha256(raw).hexdigest()})
        raw = json.dumps({"formatVersion": 1, "uid": uid, "name": name, "versions": versions}, indent=2).encode()
        self.files[f"/{uid}/index.json"] = raw

    def index(self):
        packages = []
        local = os.path.join(self.fixture, "meta", "index.json")
        if os.path.exists(local):
            with open(local, "rb") as f:
                for package in json.load(f).get("packages", []):
                    if package.get("uid") not in ("net.minecraft.java", "net.adoptium.java"):
                        packages.append(package)
        for uid, name in (("net.minecraft.java", "Java Runtimes"), ("net.adoptium.java", "Java (Adoptium)")):
            packages.append({"uid": uid, "name": name, "sha256": hashlib.sha256(self.files[f"/{uid}/index.json"]).hexdigest()})
        self.files["/index.json"] = json.dumps({"formatVersion": 1, "packages": packages}, indent=2).encode()

    def answer(self, path):
        if path in self.files:
            return self.files[path], "application/json"
        if path.startswith("/files/"):
            name = path[len("/files/"):]
            if name in self.zips:
                with LOCK:
                    bad = STATE["badZip"]
                return self.zips[name][1 if bad else 0], "application/zip"
        # Anything else of the fixture's own meta (game versions, loaders), as it is on disk.
        local = os.path.normpath(os.path.join(self.fixture, "meta", path.lstrip("/")))
        if local.startswith(os.path.join(self.fixture, "meta")) and os.path.isfile(local):
            with open(local, "rb") as f:
                return f.read(), "application/json"
        return None, None


def handler_for(catalog):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            print("%s %s" % (self.command, fmt % args), flush=True)

        def do_POST(self):
            if self.path != "/_control":
                self.send_error(404)
                return
            body = self.rfile.read(int(self.headers.get("Content-Length", 0)) or 0)
            change = json.loads(body or b"{}")
            with LOCK:
                STATE.update({"slow": 0, "down": False, "badZip": False, "badHash": False})
                STATE.update(change)
            self.send_response(200)
            self.end_headers()

        def do_GET(self):
            with LOCK:
                down, slow, bad_hash = STATE["down"], STATE["slow"], STATE["badHash"]
            if down:
                self.send_error(503)
                return
            body, kind = catalog.answer(self.path.split("?")[0])
            if body is None:
                self.send_error(404)
                return
            if bad_hash and kind == "application/zip":
                body = body[:-1] + bytes([body[-1] ^ 1])
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            if not slow or kind != "application/zip":
                self.wfile.write(body)
                return
            step = max(1024, slow // 10)
            for at in range(0, len(body), step):
                try:
                    self.wfile.write(body[at:at + step])
                    self.wfile.flush()
                except (ConnectionResetError, BrokenPipeError, ConnectionAbortedError):
                    return
                time.sleep(step / slow)

    return Handler


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("command", choices=["serve"])
    parser.add_argument("--fixture", required=True)
    parser.add_argument("--port", type=int, default=8781)
    parser.add_argument("--mojang", default="17,21")
    parser.add_argument("--adoptium", default="8,11,17,21,25")
    parser.add_argument("--slow", type=int, default=0, help="bytes per second for the zips, from the start")
    parser.add_argument("--down", action="store_true", help="answer everything with a 503, from the start")
    args = parser.parse_args()
    majors = lambda text: [int(m) for m in text.split(",") if m.strip()]
    STATE.update({"slow": args.slow, "down": args.down})
    catalog = Catalog(os.path.abspath(args.fixture), args.port, majors(args.mojang), majors(args.adoptium))
    server = ThreadingHTTPServer(("127.0.0.1", args.port), handler_for(catalog))
    print(f"serving on 127.0.0.1:{args.port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
