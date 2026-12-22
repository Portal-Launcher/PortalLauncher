# SPDX-License-Identifier: GPL-3.0-only
"""The list of parts, with vcpkg and osv.dev played by this file."""
import contextlib
import importlib.util
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

spec = importlib.util.spec_from_file_location("list_parts", Path(__file__).resolve().parents[1] / "list-parts.py")
parts = importlib.util.module_from_spec(spec)
spec.loader.exec_module(parts)


def vcpkg(url, body=None):
    name, file = url.split("/ports/")[1].split("/")
    if file == "portfile.cmake":
        return f'vcpkg_from_github(\n  OUT_SOURCE_PATH S\n  REPO "someone/{name}"\n  REF "v${{VERSION}}"\n)'
    features = {name: {"dependencies": [name]} for name in ("bzip2", "lz4", "lzma", "lzo", "zstd")}
    deeper = {"libdatachannel": ["libjuice", {"name": "vcpkg-cmake", "host": True}]}.get(name, [])
    return json.dumps({"name": name, "version": "1.2.3", "license": "MIT", "dependencies": deeper, "features": features})


class ListParts(unittest.TestCase):
    def setUp(self):
        self.file = Path(tempfile.mkdtemp()) / "parts.json"
        with mock.patch.object(parts, "fetch", vcpkg), contextlib.redirect_stdout(io.StringIO()):
            parts.write("9.9.9", self.file)
        self.made = json.loads(self.file.read_text(encoding="utf-8"))
        self.named = {p["name"]: p for p in self.made["components"]}

    def test_what_a_part_brings_with_it_is_listed_and_the_build_s_tools_are_not(self):
        self.assertIn("openssl", self.named)
        self.assertIn("libjuice", self.named)
        self.assertIn("lz4", self.named)
        self.assertNotIn("vcpkg-cmake", self.named)
        self.assertNotIn("ecm", self.named)
        self.assertRegex(self.named["Qt"]["version"], r"^\d+\.\d+\.\d+$")
        self.assertEqual(self.named["openssl"]["properties"][0]["value"], "v1.2.3")

    def test_the_same_release_gives_the_same_list(self):
        before = self.file.read_bytes()
        self.setUp()
        self.assertEqual(before, self.file.read_bytes())

    def said(self, *show):
        def osv(url, body):
            return json.dumps({"vulns": [{"id": "CVE-1"}, {"id": "CVE-2", "withdrawn": "2026"}]} if body["package"].get("name", "").endswith("/zlib") else {})

        out = io.StringIO()
        with mock.patch.object(parts, "fetch", osv), contextlib.redirect_stdout(out), self.assertRaises(SystemExit) as end:
            parts.check(self.file, bool(show))
        return out.getvalue(), end.exception.code

    def test_a_known_problem_fails_the_run_and_a_public_log_does_not_say_where(self):
        said, code = self.said()
        self.assertEqual(code, 3)
        self.assertIn("1 to look at", said)
        self.assertNotIn("zlib", said)
        self.assertNotIn("CVE", said)

    def test_the_owner_is_told_which(self):
        said, _ = self.said("names")
        self.assertIn("zlib 1.2.3: CVE-1\n", said)
        self.assertNotIn("CVE-2", said)


if __name__ == "__main__":
    unittest.main()
