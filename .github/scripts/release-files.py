#!/usr/bin/env python3
"""Downloads the files a build job made, and only those.

    release-files.py <files> <name>=<folder> [<name>=<folder> ...]

Any job of a workflow run can upload an artifact under any name, so a release never picks its files by name. Each
platform's build job (build-one.yml) gives out <files>: JSON with the id and the SHA-256 GitHub gave each artifact when
that job uploaded it. This downloads each named one by its id, checks that it belongs to this run and that its bytes
have that SHA-256, and unpacks it into its folder, which must not exist yet. Anything else stops the release.

Needs GH_TOKEN (with actions: read), GITHUB_REPOSITORY, GITHUB_RUN_ID and, away from github.com, GITHUB_API_URL.
"""

import hashlib
import http.client
import io
import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile

TRIES = 5


def fail(message: str) -> None:
    print(f"::error::{message}", file=sys.stderr)
    sys.exit(1)


class NoTokenElsewhere(urllib.request.HTTPRedirectHandler):
    """GitHub answers a download with the address of its storage, which is not to get the token."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        new = super().redirect_request(req, fp, code, msg, headers, newurl)
        if new is not None and urllib.parse.urlsplit(newurl).netloc != urllib.parse.urlsplit(req.full_url).netloc:
            new.remove_header("Authorization")
        return new


opener = urllib.request.build_opener(NoTokenElsewhere)


def get(url: str, wait: float) -> bytes:
    headers = {"Authorization": f"Bearer {os.environ['GH_TOKEN']}", "Accept": "application/vnd.github+json",
               "User-Agent": "Portal-build"}
    for attempt in range(1, TRIES + 1):
        try:
            with opener.open(urllib.request.Request(url, headers=headers), timeout=300) as answer:
                return answer.read()
        except urllib.error.HTTPError as error:
            if error.code in (400, 401, 403, 404, 410, 422):
                fail(f"{url} answers {error.code}")
            problem = error
        except (OSError, http.client.HTTPException) as error:  # the second: it broke off half way
            problem = error
        if attempt < TRIES:
            print(f"{url}: {problem}; trying again ({attempt})")
            time.sleep(attempt * wait)
    fail(f"{url}: {problem}")


def read_files(text: str) -> dict[str, tuple[str, str]]:
    try:
        given = json.loads(text)
        files = {name: (entry["id"], entry["digest"].removeprefix("sha256:")) for name, entry in given.items()}
    except (ValueError, KeyError, TypeError, AttributeError):
        fail(f"The build job's list of files cannot be read: {text!r}")
    files = {name: entry for name, entry in files.items() if entry != ("", "")}  # an upload the job left out
    for name, (number, digest) in files.items():
        if not re.fullmatch(r"[1-9][0-9]*", number) or not re.fullmatch(r"[0-9a-f]{64}", digest):
            fail(f"The build job names {name} without an id and a SHA-256: {number!r}, {digest!r}")
    return files


def take(files: dict[str, tuple[str, str]], name: str, folder: str, wait: float = 5) -> None:
    if name not in files:
        fail(f"The build job made no {name}")
    if os.path.exists(folder):
        fail(f"{folder} is there already")
    number, want = files[name]
    base = f"{os.environ.get('GITHUB_API_URL', 'https://api.github.com')}/repos/{os.environ['GITHUB_REPOSITORY']}/actions/artifacts/{number}"
    about = json.loads(get(base, wait))
    if str((about.get("workflow_run") or {}).get("id")) != os.environ["GITHUB_RUN_ID"]:
        fail(f"Artifact {number} ({name}) is not from this run")
    data = get(base + "/zip", wait)
    got = hashlib.sha256(data).hexdigest()
    if got != want:
        fail(f"Artifact {number} ({name}) is not what its build job uploaded: {got}, not {want}")
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for entry in archive.namelist():
            if entry.startswith(("/", "\\")) or ":" in entry or ".." in re.split(r"[/\\]", entry):
                fail(f"Artifact {number} ({name}) has an entry outside its folder: {entry!r}")
        archive.extractall(folder)
        count = len(archive.namelist())
    print(f"{name}: artifact {number} ({about.get('name')}), {count} files, sha256 {got}")


if __name__ == "__main__":
    if len(sys.argv) < 3 or not all("=" in word for word in sys.argv[2:]):
        sys.exit(__doc__)
    listed = read_files(sys.argv[1])
    for word in sys.argv[2:]:
        take(listed, *word.split("=", 1))
