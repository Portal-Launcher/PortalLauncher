"""How a release gets its files, and the programs that make them: python3 -m unittest discover -s .github/scripts/tests"""

import contextlib
import hashlib
import http.server
import importlib.util
import io
import json
import os
import pathlib
import re
import tempfile
import threading
import unittest
import zipfile

SCRIPTS = pathlib.Path(__file__).resolve().parents[1]
GITHUB = SCRIPTS.parent
RUN = "77"


def load(name: str):
    spec = importlib.util.spec_from_file_location(name.replace("-", "_"), SCRIPTS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


files, tool = load("release-files"), load("fetch-tool")


def zipped(entries: dict[str, bytes]) -> bytes:
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as archive:
        for name, data in entries.items():
            archive.writestr(name, data)
    return out.getvalue()


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class Served(unittest.TestCase):
    """A stand-in for GitHub's API and, on a second port, for the storage it sends a download on to."""

    def setUp(self):
        case = self
        self.artifacts, self.plain, self.seen, self.stumbles = {}, {}, [], 0

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def reply(self, code, data=b"", headers=()):
                self.send_response(code)
                for name, value in headers:
                    self.send_header(name, value)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

            def do_GET(self):
                case.seen.append((self.server.server_port, self.path, self.headers.get("Authorization")))
                if case.stumbles:
                    case.stumbles -= 1
                    return self.reply(503)
                if self.path in case.plain:
                    return self.reply(200, case.plain[self.path])
                about = re.fullmatch(r"/repos/o/r/actions/artifacts/(\d+)(/zip)?", self.path)
                blob = re.fullmatch(r"/blob/(\d+)", self.path)
                if about and about[1] in case.artifacts:
                    name, run, data = case.artifacts[about[1]]
                    if about[2]:
                        return self.reply(302, headers=[("Location", f"http://127.0.0.1:{case.storage.server_port}/blob/{about[1]}")])
                    return self.reply(200, json.dumps({"name": name, "workflow_run": {"id": int(run)}}).encode())
                if blob and blob[1] in case.artifacts:
                    return self.reply(200, case.artifacts[blob[1]][2])
                self.reply(404)

        self.api, self.storage = (http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) for _ in range(2))
        for server in (self.api, self.storage):
            threading.Thread(target=server.serve_forever, args=(0.02,), daemon=True).start()
            self.addCleanup(server.server_close)
            self.addCleanup(server.shutdown)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = pathlib.Path(folder.name)
        os.environ.update(GH_TOKEN="the-token", GITHUB_REPOSITORY="o/r", GITHUB_RUN_ID=RUN,
                          GITHUB_API_URL=f"http://127.0.0.1:{self.api.server_port}")

    def refused(self, words: str, do, *args):
        said = io.StringIO()
        with contextlib.redirect_stderr(said), contextlib.redirect_stdout(io.StringIO()), self.assertRaises(SystemExit):
            do(*args)
        self.assertIn(words, said.getvalue())

    def take(self, listed: str, name: str):
        with contextlib.redirect_stdout(io.StringIO()):
            files.take(files.read_files(listed), name, str(self.dir / name), 0)


class ReleaseFiles(Served):
    def listed(self, number: str, data: bytes) -> str:
        return json.dumps({"zip": {"id": number, "digest": sha(data)}})

    def test_takes_what_the_job_made(self):
        data = zipped({"portallauncher.exe": b"program", "iconengines/x.dll": b"library"})
        self.artifacts["5"] = ("PortalLauncher-Windows-MSVC-abc-Release", RUN, data)
        self.take(self.listed("5", data), "zip")
        self.assertEqual((self.dir / "zip/portallauncher.exe").read_bytes(), b"program")
        self.assertEqual((self.dir / "zip/iconengines/x.dll").read_bytes(), b"library")

    def test_another_job_s_artifact_of_the_same_kind_is_left_out(self):
        data = zipped({"portallauncher.exe": b"program"})
        self.artifacts["5"] = ("PortalLauncher-Windows-MSVC-abc-Release", RUN, data)
        self.artifacts["9"] = ("PortalLauncher-Windows-MSVC-zzz-Release", RUN, zipped({"portallauncher.exe": b"other", "more.dll": b"x"}))
        self.take(self.listed("5", data), "zip")
        self.assertEqual([p.name for p in (self.dir / "zip").iterdir()], ["portallauncher.exe"])
        self.assertEqual((self.dir / "zip/portallauncher.exe").read_bytes(), b"program")

    def test_other_bytes_stop_it(self):
        data = zipped({"a": b"1"})
        self.artifacts["5"] = ("n", RUN, zipped({"a": b"2"}))
        self.refused("is not what its build job uploaded", self.take, self.listed("5", data), "zip")
        self.assertFalse((self.dir / "zip").exists())

    def test_another_run_stops_it(self):
        data = zipped({"a": b"1"})
        self.artifacts["5"] = ("n", "78", data)
        self.refused("is not from this run", self.take, self.listed("5", data), "zip")

    def test_an_entry_outside_the_folder_stops_it(self):
        for entry in ("../a", "x/../../a", "/a", "..\\a"):
            data = zipped({entry: b"1"})
            self.artifacts["5"] = ("n", RUN, data)
            self.refused("outside its folder", self.take, self.listed("5", data), "zip")

    def test_nothing_named_stops_it(self):
        self.refused("made no zip", self.take, "{}", "zip")
        for bad in ("", "null", "[]", '{"zip":{"id":"","digest":""}}', '{"zip":{"id":"5","digest":"abc"}}',
                    '{"zip":{"id":"../5","digest":"%s"}}' % ("a" * 64), '{"zip":{"id":5,"digest":"%s"}}' % ("a" * 64)):
            with self.assertRaises((SystemExit, TypeError)), contextlib.redirect_stderr(io.StringIO()):
                self.take(bad, "zip")

    def test_the_token_stays_with_github(self):
        data = zipped({"a": b"1"})
        self.artifacts["5"] = ("n", RUN, data)
        self.take(self.listed("5", data), "zip")
        for port, _, token in self.seen:
            self.assertEqual(token, "Bearer the-token" if port == self.api.server_port else None)

    def test_tries_again_when_github_stumbles(self):
        data = zipped({"a": b"1"})
        self.artifacts["5"] = ("n", RUN, data)
        self.stumbles = 2
        self.take(self.listed("5", data), "zip")
        self.assertTrue((self.dir / "zip/a").exists())


class Tools(Served):
    def fetch(self, want: bytes, target: str):
        tools = {"t": (sha(want), f"http://127.0.0.1:{self.api.server_port}/t")}
        with contextlib.redirect_stdout(io.StringIO()):
            tool.fetch("t", target, tools, 0)

    def test_the_very_file(self):
        self.plain["/t"], self.stumbles = b"tool", 2
        self.fetch(b"tool", str(self.dir / "bin/t"))
        self.assertEqual((self.dir / "bin/t").read_bytes(), b"tool")

    def test_another_file_is_not_used(self):
        self.plain["/t"] = b"changed"
        self.refused("is another file", self.fetch, b"tool", str(self.dir / "t"))
        self.assertFalse((self.dir / "t").exists())

    def test_a_file_that_is_gone_says_what_to_do(self):
        self.refused("Choose its new version", self.fetch, b"tool", str(self.dir / "t"))

    def test_the_list_itself(self):
        for name, (_, url) in tool.read_tools().items():
            self.assertTrue(url.startswith("https://github.com/"), name)
            self.assertNotIn("/latest/", url, name)


class Workflows(unittest.TestCase):
    """What the workflows may not go back to."""

    @staticmethod
    def text(path: str) -> str:
        lines = (GITHUB / path).read_text(encoding="utf-8").splitlines()
        return "\n".join(line for line in lines if not line.lstrip().startswith("#"))

    def test_programs_come_from_the_list(self):
        for path in [*GITHUB.glob("workflows/*.yml"), *GITHUB.glob("actions/**/action.yml")]:
            text = self.text(str(path.relative_to(GITHUB))).replace("\\\n", " ")
            for line in text.splitlines():
                for repo in re.findall(r"gh release download.*(?:--repo|-R)[ =]+(\S+)", line):
                    self.assertIn(repo, ('"$GITHUB_REPOSITORY"', '"$REPO"'), f"{path.name}: use fetch-tool.py")

    def test_a_release_takes_files_by_id(self):
        for name in ("release.yml", "add-to-release.yml"):
            text = self.text(f"workflows/{name}")
            self.assertNotIn("download-artifact", text, name)
            self.assertIn("release-files.py", text, name)

    def test_only_windows_and_debug_macos_write_packages(self):
        jobs = re.split(r"(?m)^  (?=[a-z_]+:$)", self.text("workflows/build.yml").split("\njobs:\n")[1])
        given = {job.split(":", 1)[0]: job for job in jobs if job.strip()}
        self.assertEqual({n for n, job in given.items() if "packages: write" in job}, {"windows", "macos"})
        self.assertEqual({n for n, job in given.items() if "id-token: write" in job}, {"windows"})
        self.assertNotIn("matrix", given["windows"])

    def test_a_release_is_compiled_from_scratch(self):
        self.assertIn("from-scratch: ${{ github.ref_type == 'tag' || inputs.for-release != '' }}", self.text("workflows/build-one.yml"))
        setup = self.text("actions/setup-dependencies/action.yml")
        for step in re.split(r"(?m)^    - name: ", setup):
            if "actions/cache" in step:
                self.assertIn("inputs.from-scratch != 'true'", step)


if __name__ == "__main__":
    unittest.main()
