#!/usr/bin/env python3
"""Signs a release's portal-files.json, and checks the update engine holds Portal's own keys.

The engine (libraries/portal-update) installs nothing whose portal-files.json Portal's key did not sign. Its two
public keys are in libraries/portal-update/src/manifest-keys.h: the first signs every release, the second is kept
offline for the day the first is lost. They are Portal's own (bd3e3b084). Before that they were the tests' own keys,
whose private halves are in the repository, and nothing built with those may ever be published.

    manifest-keys.py require-real <manifest-keys.h>
        Fails while the engine holds the tests' keys. Every workflow that publishes a program with the engine in it
        runs this first.
    manifest-keys.py sign <portal-files.json> <portal-files.json.sig> --keys <manifest-keys.h>
                          [--key-file <pem>] [--expect <public key hex>]
        Signs with the private key in $PORTAL_MANIFEST_KEY (PEM), or --key-file, after checking it is the private
        half of the engine's first key (or of --expect), then checks the signature as the engine will.
    manifest-keys.py verify <portal-files.json> <portal-files.json.sig> --keys <manifest-keys.h>
    manifest-keys.py check-tag <ref>
        Fails unless the ref is a release tag Portal signs: x.y.z, or a pre-release x.y.z-alpha.N, -beta.N or -rc.N
        (refs/tags/ in front or not). The Manifest environment lets any tag matching [0-9]*.[0-9]*.[0-9]* deploy,
        which 1.2.3-x and 1.2.3.4 match too: release.yml signs only what this takes.

The signature file is one line: the hex of the ECDSA P-256 signature, r || s, 32 bytes each, of the SHA-256 of the
manifest's exact bytes. The private key is never printed, and its file is gone before this script ends. Needs only
python3 and openssl.
"""

import argparse
import base64
import glob
import os
import re
import subprocess
import sys
import tempfile

SPKI_P256 = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d030107034200") + b"\x04"


def fail(message: str) -> None:
    print(f"::error::{message}", file=sys.stderr)
    sys.exit(1)


def read_keys(header: str) -> tuple[bool, list[str]]:
    with open(header, encoding="utf-8") as f:
        text = f.read()
    test = re.search(r"kTestManifestKeys\s*=\s*(true|false)", text)
    block = re.search(r"kManifestKeys\[2\]\s*=\s*\{([^}]*)\}", text)
    keys = re.findall(r'"([0-9a-fA-F]{128})"', block.group(1)) if block else []
    if not test or len(keys) != 2:
        fail(f"{header}: no kTestManifestKeys, or not two keys")
    return test.group(1) == "true", [k.lower() for k in keys]


def openssl(*args: str, data: bytes | None = None) -> bytes:
    result = subprocess.run(["openssl", *args], input=data, capture_output=True)
    if result.returncode != 0:
        # openssl's own words, which never hold the key
        fail("openssl " + args[0] + ": " + result.stderr.decode("utf-8", "replace").strip())
    return result.stdout


def pem_public(key_hex: str) -> str:
    der = SPKI_P256 + bytes.fromhex(key_hex)
    return "-----BEGIN PUBLIC KEY-----\n" + base64.encodebytes(der).decode("ascii") + "-----END PUBLIC KEY-----\n"


def der_integer(value: bytes) -> bytes:
    value = value.lstrip(b"\x00") or b"\x00"
    if value[0] & 0x80:
        value = b"\x00" + value
    return b"\x02" + bytes([len(value)]) + value


def to_der(raw: bytes) -> bytes:
    body = der_integer(raw[:32]) + der_integer(raw[32:])
    return b"\x30" + bytes([len(body)]) + body


def from_der(der: bytes) -> bytes:
    # SEQUENCE { INTEGER r, INTEGER s }, each at most 33 bytes: short lengths only
    if len(der) < 8 or der[0] != 0x30 or der[1] != len(der) - 2:
        fail("openssl gave a signature this script cannot read")
    out = b""
    at = 2
    for _ in range(2):
        if der[at] != 0x02:
            fail("openssl gave a signature this script cannot read")
        length = der[at + 1]
        value = der[at + 2 : at + 2 + length].lstrip(b"\x00")
        if len(value) > 32:
            fail("openssl gave a signature this script cannot read")
        out += value.rjust(32, b"\x00")
        at += 2 + length
    return out


def verified(manifest: str, signature_hex: str, key_hex: str, scratch: str) -> bool:
    try:
        raw = bytes.fromhex(signature_hex)
    except ValueError:
        return False
    if len(raw) != 64:
        return False
    public = os.path.join(scratch, "public.pem")
    with open(public, "w", encoding="ascii") as f:
        f.write(pem_public(key_hex))
    signature = os.path.join(scratch, "signature.der")
    with open(signature, "wb") as f:
        f.write(to_der(raw))
    result = subprocess.run(["openssl", "dgst", "-sha256", "-verify", public, "-signature", signature, manifest], capture_output=True)
    return result.returncode == 0


def test_keys(header: str) -> set[str]:
    """The tests' own public keys, whose private halves are in the repository: kTestKeys and tests/keys/*.pub."""
    with open(header, encoding="utf-8") as f:
        text = f.read()
    block = re.search(r"kTestKeys\[2\]\s*=\s*\{([^}]*)\}", text)
    keys = {k.lower() for k in re.findall(r'"([0-9a-fA-F]{128})"', block.group(1))} if block else set()
    pubs = glob.glob(os.path.join(os.path.dirname(os.path.abspath(header)), "..", "tests", "keys", "*.pub"))
    for pub in pubs:
        with open(pub, encoding="ascii") as f:
            keys.add(f.read().strip().lower())
    if len(keys) < 2 or not pubs:
        fail(f"{header}: the tests' keys (kTestKeys, tests/keys/*.pub) were not found, so the engine's keys cannot be told from them")
    return keys


# Portal's own keys are made once: every engine out there trusts them, so new ones would strand every install.
PUT_BACK = ("Put Portal's own keys back (git checkout bd3e3b084 -- libraries/portal-update/src/manifest-keys.h), "
            "commit, and tag again; never make new keys, and never edit the flag by hand.")


def require_real(args: argparse.Namespace) -> int:
    test, keys = read_keys(args.header)
    # the flag, and the keys themselves: a flag set to false by hand with the tests' keys still there is caught too
    known = [k for k in keys if k in test_keys(args.header)]
    if known and not test:
        fail("manifest-keys.h says kTestManifestKeys = false, but kManifestKeys holds the tests' own key "
             f"{known[0][:16]}..., whose private half is in the repository. " + PUT_BACK)
    if test or known:
        fail("The update engine still holds the tests' own manifest keys (libraries/portal-update/src/manifest-keys.h), whose "
             "private halves are in the repository. Nothing built with them may be published. " + PUT_BACK)
    print("The engine holds Portal's own manifest keys")
    return 0


def sign(args: argparse.Namespace) -> int:
    _, keys = read_keys(args.keys)
    expect = (args.expect or keys[0]).lower()
    with tempfile.TemporaryDirectory() as scratch:
        key_file = args.key_file
        if not key_file:
            pem = os.environ.get("PORTAL_MANIFEST_KEY", "")
            # from the first line of the PEM on: a byte-order mark or a blank line before it is not the key's
            pem = pem[pem.find("-----BEGIN") :] if "-----BEGIN" in pem else ""
            if "PRIVATE KEY" not in pem:
                fail("PORTAL_MANIFEST_KEY is not set, so the manifest cannot be signed: it is a secret of the Manifest "
                     "environment alone, which only a release tag may deploy to. Never make new keys: every engine out "
                     "there trusts Portal's own (README.md, \"Signed manifests\").")
            key_file = os.path.join(scratch, "key.pem")
            descriptor = os.open(key_file, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            with os.fdopen(descriptor, "w", encoding="ascii") as f:
                f.write(pem.strip() + "\n")
        # the key's own public half must be the one the engine holds, or nothing signed with it would install
        spki = openssl("pkey", "-in", key_file, "-pubout", "-outform", "DER")
        if len(spki) != len(SPKI_P256) + 64 or not spki.startswith(SPKI_P256):
            fail("The signing key is not an ECDSA P-256 key")
        public = spki[len(SPKI_P256) :].hex()
        if public != expect:
            if not args.expect and public == keys[1]:
                print("::warning::Signing with the backup key: the engine takes it, but make a new primary key soon")
            else:
                fail("The signing key is not the private half of the engine's key in manifest-keys.h")
        der = openssl("dgst", "-sha256", "-sign", key_file, args.manifest)
        signature = from_der(der).hex()
        if not verified(args.manifest, signature, public, scratch):
            fail("The signature just made does not check out")
    with open(args.signature, "w", encoding="ascii", newline="\n") as f:
        f.write(signature + "\n")
    print(f"Signed {args.manifest} with the key {public[:16]}...")
    return 0


def verify(args: argparse.Namespace) -> int:
    _, keys = read_keys(args.keys)
    with open(args.signature, encoding="ascii") as f:
        lines = [line.strip() for line in f if line.strip()]
    with tempfile.TemporaryDirectory() as scratch:
        for line in lines:
            for key in keys:
                if verified(args.manifest, line, key, scratch):
                    print(f"{args.manifest} is signed by the key {key[:16]}...")
                    return 0
    fail(f"{args.manifest} is not signed by either of the engine's keys")
    return 1


# x.y.z, numbers without leading zeros, and the pre-releases of the beta channel; nothing else is ever signed
RELEASE_TAG = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-(alpha|beta|rc)\.(0|[1-9][0-9]*))?")


def check_tag(args: argparse.Namespace) -> int:
    ref = args.ref
    if ref.startswith("refs/"):
        if not ref.startswith("refs/tags/"):
            fail(f"{ref} is not a tag: only a release tag is signed")
        ref = ref[len("refs/tags/"):]
    if not RELEASE_TAG.fullmatch(ref):
        fail(f"{ref!r} is not a release tag (x.y.z, or x.y.z-alpha.N, -beta.N or -rc.N): it is not signed")
    print(f"{ref} is a release tag")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    real = commands.add_parser("require-real")
    real.add_argument("header")
    real.set_defaults(run=require_real)
    s = commands.add_parser("sign")
    s.add_argument("manifest")
    s.add_argument("signature")
    s.add_argument("--keys", required=True)
    s.add_argument("--key-file")
    s.add_argument("--expect")
    s.set_defaults(run=sign)
    v = commands.add_parser("verify")
    v.add_argument("manifest")
    v.add_argument("signature")
    v.add_argument("--keys", required=True)
    v.set_defaults(run=verify)
    t = commands.add_parser("check-tag")
    t.add_argument("ref")
    t.set_defaults(run=check_tag)
    args = parser.parse_args()
    return args.run(args)


if __name__ == "__main__":
    sys.exit(main())
