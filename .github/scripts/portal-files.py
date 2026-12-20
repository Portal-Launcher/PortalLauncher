#!/usr/bin/env python3
"""Write and check portal-files.json, the file manifest of a release.

The update engine (libraries/portal-update) fetches each changed file of a release with one HTTP range request on
the release's zip. This writes the manifest that makes that possible, from the zip CI just made, and checks it the
way a client will use it: every entry is fetched back by range from a local HTTP server, unpacked and compared
with its size and sha256. A release whose manifest does not hold up is not published.

Usage:
  portal-files.py write <zip> <version> <out.json>
  portal-files.py check <manifest.json> <zip>
  portal-files.py selftest <path-rules.json>   (the engine's path rules agree with these)

The format is in libraries/portal-update/README.md.
"""

import datetime
import hashlib
import http.server
import json
import os
import re
import struct
import sys
import threading
import urllib.request
import zipfile
import zlib

SCHEMA = 1
PLATFORM = "windows-x64"
LOCAL_HEADER = struct.Struct("<IHHHHHIIIHH")
LOCAL_SIGNATURE = 0x04034B50
DEVICE_NAMES = {"con", "prn", "aux", "nul", "conin$", "conout$"} | {f"{p}{n}" for p in ("com", "lpt") for n in "0123456789¹²³"}
# the engine's own files, and the installer's own copy, which it keeps beside Portal for Windows' Modify and Uninstall
RESERVED = {"portal-install.json", ".portal-update", "portallauncherinstaller.exe"}
# what a release publishes beside the zip and never installs: never in the zip
RELEASE_ONLY = re.compile(r"(portal-files\.json(\.sig)?|portal-latest\.txt|portallauncher-setup.*\.exe|portallauncher-symbols.*\.zip|"
                          r".*\.(pdb|ilk|exp|zsync|appimage|dmg))", re.IGNORECASE)


def fail(message: str) -> None:
    print(f"::error::{message}", file=sys.stderr)
    sys.exit(1)


def unsafe(path: str) -> str:
    """Why the engine would refuse this path, or an empty string. The engine's rules (README.md), checked against the
    same table (libraries/portal-update/tests/path-rules.json, `selftest`), so CI refuses whatever the engine would."""
    if not path:
        return "empty"
    try:
        if len(path.encode("utf-8")) > 1024:
            return "too long"
    except UnicodeEncodeError:
        return "not UTF-8"
    if "\\" in path or ":" in path:
        return "backslash or colon"
    if path.startswith("/"):
        return "absolute"
    if any(ord(c) < 32 or ord(c) == 127 for c in path):
        return "control character"
    if any(c in path for c in '<>"|?*'):
        return "a character Windows refuses"
    segments = path.split("/")
    for segment in segments:
        if segment in ("", ".", ".."):
            return f"segment {segment!r}"
        if segment.endswith((".", " ")):
            return "segment ends in a dot or space"
        if segment.split(".")[0].lower() in DEVICE_NAMES:
            return "a Windows device name"
        if re.search(r"~[0-9]", segment):
            return "a short (8.3) name"
    if segments[0].lower() in RESERVED:
        return "a name the engine keeps for itself"
    return ""


def refused_by_ci(path: str) -> str:
    """unsafe(), and also anything that is not ASCII: then folding case is the same whichever side does it."""
    why = unsafe(path)
    if not why and not path.isascii():
        why = "not ASCII"
    return why


def file_and_folder(paths: list) -> str:
    """A path that is a file and also, case ignored, a folder another path needs, or an empty string."""
    files = {p.lower() for p in paths}
    for p in paths:
        parts = p.lower().split("/")
        for i in range(1, len(parts)):
            if "/".join(parts[:i]) in files:
                return p
    return ""


def selftest(rules_path: str) -> int:
    with open(rules_path, encoding="utf-8") as f:
        rules = json.load(f)
    wrong = [p for p in rules["bad"] if not refused_by_ci(p)]
    wrong += [p for p in rules["good"] if p.isascii() and unsafe(p)]
    if file_and_folder(["a/b", "A"]) != "a/b" or file_and_folder(["a/b", "a/c"]):
        wrong.append("file and folder")
    if wrong:
        fail(f"portal-files.py and the engine disagree on {wrong[:5]!r}")
    print(f"{len(rules['good']) + len(rules['bad'])} path rules agree with the engine's")
    return 0


def sha256_file(path: str) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def write(zip_path: str, version: str, out_path: str) -> int:
    if not re.fullmatch(r"[0-9A-Za-z.+-]{1,64}", version):
        fail(f"{version!r} is not a version")
    files = []
    seen = {}
    with zipfile.ZipFile(zip_path) as archive, open(zip_path, "rb") as raw:
        for info in archive.infolist():
            if info.is_dir():
                continue
            path = info.filename
            why = refused_by_ci(path)
            if why:
                fail(f"{zip_path}: {path!r} would be refused by the engine ({why})")
            key = path.lower()
            # what a release keeps beside the install (PortalLauncher-Symbols-<v>.zip) is never installed, so it
            # must never be in the zip the manifest lists
            if RELEASE_ONLY.fullmatch(key.rsplit("/", 1)[-1]) or key.rsplit("/", 1)[-1] == "symbols.txt":
                fail(f"{zip_path}: {path!r} is published beside the install, never in it (symbols, Setup, manifest, latest)")
            if key in seen:
                fail(f"{zip_path}: {path!r} and {seen[key]!r} are the same file on Windows")
            seen[key] = path
            if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
                fail(f"{zip_path}: {path!r} uses zip method {info.compress_type}; only stored and deflate are read")
            if info.flag_bits & 0x1:
                fail(f"{zip_path}: {path!r} is encrypted")
            raw.seek(info.header_offset)
            header = raw.read(LOCAL_HEADER.size)
            fields = LOCAL_HEADER.unpack(header)
            if fields[0] != LOCAL_SIGNATURE:
                fail(f"{zip_path}: no local header for {path!r} at {info.header_offset}")
            name_length, extra_length = fields[9], fields[10]
            data = info.header_offset + LOCAL_HEADER.size + name_length + extra_length
            digest = hashlib.sha256()
            size = 0
            with archive.open(info) as entry:  # checks the CRC-32 as it reads
                for block in iter(lambda: entry.read(1 << 20), b""):
                    digest.update(block)
                    size += len(block)
            if size != info.file_size:
                fail(f"{zip_path}: {path!r} unpacked to {size} bytes, not {info.file_size}")
            files.append({
                "path": path,
                "size": size,
                "sha256": digest.hexdigest(),
                "offset": info.header_offset,
                "data": data,
                "csize": info.compress_size,
                "method": info.compress_type,
            })
    if not files:
        fail(f"{zip_path} holds no files")
    files.sort(key=lambda f: f["offset"])
    clash = file_and_folder([f["path"] for f in files])
    if clash:
        fail(f"{zip_path}: {clash!r} needs a folder that is also a file")
    manifest = {
        "schema": SCHEMA,
        "version": version,
        "platform": PLATFORM,
        "published": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "archive": {"name": os.path.basename(zip_path), "size": os.path.getsize(zip_path), "sha256": sha256_file(zip_path)},
        "files": files,
    }
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        json.dump(manifest, out, separators=(",", ":"))
        out.write("\n")
    total = sum(f["size"] for f in files)
    print(f"{out_path}: {len(files)} files, {total} bytes installed, from {manifest['archive']['size']} bytes of zip")
    return 0


class RangeHandler(http.server.BaseHTTPRequestHandler):
    """Serves one file, answering single ranges with 206 like GitHub's storage does."""

    protocol_version = "HTTP/1.1"
    path_on_disk = ""

    def log_message(self, *args):  # quiet
        pass

    def do_GET(self):
        size = os.path.getsize(self.path_on_disk)
        match = re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers.get("Range", ""))
        if not match:
            self.send_error(416)
            return
        start, end = int(match[1]), int(match[2])
        if start > end or end >= size:
            self.send_response(416)
            self.send_header("Content-Range", f"bytes */{size}")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(206)
        self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        self.send_header("Content-Length", str(end - start + 1))
        self.end_headers()
        with open(self.path_on_disk, "rb") as handle:
            handle.seek(start)
            left = end - start + 1
            while left:
                block = handle.read(min(left, 1 << 20))
                self.wfile.write(block)
                left -= len(block)


def fetch(url: str, start: int, length: int) -> bytes:
    if length == 0:
        return b""
    request = urllib.request.Request(url, headers={"Range": f"bytes={start}-{start + length - 1}"})
    with urllib.request.urlopen(request) as answer:
        if answer.status != 206:
            fail(f"range {start}+{length}: status {answer.status}")
        body = answer.read()
    if len(body) != length:
        fail(f"range {start}+{length}: {len(body)} bytes came back")
    return body


def check(manifest_path: str, zip_path: str) -> int:
    with open(manifest_path, encoding="utf-8") as handle:
        manifest = json.load(handle)
    if manifest.get("schema") != SCHEMA or manifest.get("platform") != PLATFORM:
        fail(f"{manifest_path}: schema {manifest.get('schema')}, platform {manifest.get('platform')}")
    archive = manifest["archive"]
    if archive["name"] != os.path.basename(zip_path):
        fail(f"{manifest_path} describes {archive['name']}, not {os.path.basename(zip_path)}")
    if archive["size"] != os.path.getsize(zip_path) or archive["sha256"] != sha256_file(zip_path):
        fail(f"{manifest_path}: the zip's size or sha256 is not the one the manifest gives")

    with zipfile.ZipFile(zip_path) as zf:
        in_zip = {i.filename for i in zf.infolist() if not i.is_dir()}
    files = manifest["files"]
    listed = [f["path"] for f in files]
    if len(set(p.lower() for p in listed)) != len(listed):
        fail(f"{manifest_path} lists a path twice")
    if file_and_folder(listed):
        fail(f"{manifest_path}: {file_and_folder(listed)!r} needs a folder that is also a file")
    if set(listed) != in_zip:
        fail(f"{manifest_path} and the zip disagree on {sorted(set(listed) ^ in_zip)[:5]}")
    if [f["offset"] for f in files] != sorted(f["offset"] for f in files):
        fail(f"{manifest_path}: files are not in archive order")

    RangeHandler.path_on_disk = zip_path
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), RangeHandler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_address[1]}/{archive['name']}"
    try:
        for entry in files:
            path = entry["path"]
            why = refused_by_ci(path)
            if why:
                fail(f"{path!r} would be refused by the engine ({why})")
            if entry["method"] not in (0, 8):
                fail(f"{path}: method {entry['method']}")
            # the local header, fetched as a client sees it: its name must be this path
            head = fetch(url, entry["offset"], entry["data"] - entry["offset"])
            if len(head) < LOCAL_HEADER.size:
                fail(f"{path}: data starts inside its own local header")
            fields = LOCAL_HEADER.unpack(head[: LOCAL_HEADER.size])
            name = head[LOCAL_HEADER.size : LOCAL_HEADER.size + fields[9]]
            if fields[0] != LOCAL_SIGNATURE or LOCAL_HEADER.size + fields[9] + fields[10] != len(head):
                fail(f"{path}: offset or data is not where its local header says")
            if name.decode("utf-8", "replace") != path and name.decode("cp437", "replace") != path:
                fail(f"{path}: the local header at {entry['offset']} names {name!r}")
            body = fetch(url, entry["data"], entry["csize"])
            if entry["method"] == 8:
                inflater = zlib.decompressobj(-15)
                body = inflater.decompress(body) + inflater.flush()
                if not inflater.eof:
                    fail(f"{path}: its deflate stream does not end within csize")
            if len(body) != entry["size"] or hashlib.sha256(body).hexdigest() != entry["sha256"]:
                fail(f"{path}: fetched by range, it is not the file the manifest describes")
    finally:
        server.shutdown()
    print(f"{manifest_path}: all {len(files)} files fetched back by range from {archive['name']} and checked")
    return 0


def main() -> int:
    if len(sys.argv) == 5 and sys.argv[1] == "write":
        return write(sys.argv[2], sys.argv[3], sys.argv[4])
    if len(sys.argv) == 4 and sys.argv[1] == "check":
        return check(sys.argv[2], sys.argv[3])
    if len(sys.argv) == 3 and sys.argv[1] == "selftest":
        return selftest(sys.argv[2])
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
