#!/usr/bin/env python3
"""Downloads one of the programs in .github/tools.txt, and keeps it only if it is exactly the file written there.

    fetch-tool.py <name> <where to put it>

The file is made executable. A download that fails is tried again; one that arrives and is another file stops the
build, and nothing is left where it would have gone.
"""

import hashlib
import http.client
import os
import sys
import time
import urllib.error
import urllib.request

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools.txt")
TRIES = 5


def fail(message: str) -> None:
    print(f"::error::{message}", file=sys.stderr)
    sys.exit(1)


def read_tools(path: str = TOOLS) -> dict[str, tuple[str, str]]:
    tools = {}
    with open(path, encoding="utf-8") as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            words = line.split()
            if len(words) != 3 or len(words[1]) != 64 or set(words[1]) - set("0123456789abcdef") or words[0] in tools:
                fail(f"{path}:{number} is not a name, a SHA-256 and an address, each name once")
            tools[words[0]] = (words[1], words[2])
    return tools


def fetch(name: str, target: str, tools: dict[str, tuple[str, str]], wait: float = 5) -> None:
    if name not in tools:
        fail(f"{name} is not in .github/tools.txt")
    want, url = tools[name]
    for attempt in range(1, TRIES + 1):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Portal-build"}), timeout=120) as answer:
                data = answer.read()
            break
        except urllib.error.HTTPError as error:
            if error.code == 404:
                fail(f"{name} is no longer at {url}. Choose its new version in .github/tools.txt")
            problem = error
        except (OSError, http.client.HTTPException) as error:  # the second: it broke off half way
            problem = error
        if attempt == TRIES:
            fail(f"{name} could not be downloaded from {url}: {problem}")
        print(f"{name}: {problem}; trying again ({attempt})")
        time.sleep(attempt * wait)
    got = hashlib.sha256(data).hexdigest()
    if got != want:
        fail(f"{name} from {url} is another file than .github/tools.txt names: {got}, not {want}. Not used")
    target = os.path.expanduser(target)
    os.makedirs(os.path.dirname(os.path.abspath(target)), exist_ok=True)
    with open(target, "wb") as f:
        f.write(data)
    os.chmod(target, 0o755)
    print(f"{name}: {url} ({got})")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    fetch(sys.argv[1], sys.argv[2], read_tools())
