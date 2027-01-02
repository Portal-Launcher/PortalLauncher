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
import subprocess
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
        self.breaks = 0

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def reply(self, code, data=b"", headers=()):
                self.send_response(code)
                for name, value in headers:
                    self.send_header(name, value)
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                if case.breaks and code == 200:
                    case.breaks -= 1
                    data = data[: len(data) // 2]
                    self.close_connection = True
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

    def test_tries_again_when_a_download_breaks_off(self):
        data = zipped({"a": b"1" * 5000})
        self.artifacts["5"] = ("n", RUN, data)
        self.breaks = 2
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

    def test_a_download_that_breaks_off_is_tried_again(self):
        self.plain["/t"], self.breaks = b"tool" * 1000, 2
        self.fetch(b"tool" * 1000, str(self.dir / "t"))
        self.assertEqual((self.dir / "t").read_bytes(), b"tool" * 1000)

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


GH = """#!/usr/bin/env bash
# a stand-in for gh: one release, kept in $STATE
echo "$*" >> "$STATE/calls"
hold() { for f in "$@"; do case "$f" in -*) ;; *) [ -f "$f" ] && echo "sha256:$(sha256sum "$f" | cut -d' ' -f1)  $f" >> "$STATE/assets" ;; esac; done; }
case "$1 $2" in
  "api --paginate") [ -e "$STATE/away" ] && exit 1; cat "$STATE/release" 2> /dev/null || true ;;
  "api repos/o/r/releases/7/assets?per_page=100") cat "$STATE/assets" ;;
  "release create") hold "${@:11}"; echo "true 7" > "$STATE/release" ;;
  "release upload") : > "$STATE/assets"; hold "${@:5}"; cat "$STATE/extra" >> "$STATE/assets" 2> /dev/null || true ;;
  "release edit") ;;
  "release view") echo 7 ;;
esac
"""


@unittest.skipIf(os.name == "nt", "a bash script for the Linux machine that makes releases")
class Draft(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = pathlib.Path(folder.name)
        (self.dir / "gh").write_text(GH, encoding="utf-8")
        (self.dir / "gh").chmod(0o755)
        for name in ("a.zip", "b.exe", "notes.md"):
            (self.dir / name).write_text(name, encoding="utf-8")

    def run_it(self, version="2.3.0"):
        env = {**os.environ, "PATH": f"{self.dir}:{os.environ['PATH']}", "STATE": str(self.dir), "GH_REPO": "o/r", "GITHUB_OUTPUT": str(self.dir / "out")}
        done = subprocess.run(["bash", str(SCRIPTS / "draft-release.sh"), version, "notes.md", "a.zip", "b.exe"], cwd=self.dir, env=env, capture_output=True, text=True)
        return done.returncode, done.stdout + done.stderr, (self.dir / "calls").read_text(encoding="utf-8")

    def test_makes_the_draft(self):
        code, said, calls = self.run_it()
        self.assertEqual(code, 0, said)
        self.assertIn("release create 2.3.0 --draft --verify-tag", calls)
        self.assertIn("--prerelease=false", calls)
        self.assertEqual((self.dir / "out").read_text(encoding="utf-8"), "id=7\n")

    def test_goes_on_with_its_own_draft(self):
        (self.dir / "release").write_text("true 7\n", encoding="utf-8")
        code, said, calls = self.run_it("2.3.0-beta.1")
        self.assertEqual(code, 0, said)
        self.assertNotIn("release create", calls)
        self.assertIn("--prerelease=true", calls)

    def test_never_touches_one_that_is_out(self):
        (self.dir / "release").write_text("false 7\n", encoding="utf-8")
        code, said, calls = self.run_it()
        self.assertEqual(code, 1)
        self.assertIn("published already", said)
        self.assertNotIn("release ", calls.replace("releases", ""))

    def test_github_away_is_not_an_empty_list(self):
        (self.dir / "away").touch()
        code, _, calls = self.run_it()
        self.assertNotEqual(code, 0)
        self.assertNotIn("release create", calls)

    def test_another_file_on_the_draft_stops_it(self):
        (self.dir / "release").write_text("true 7\n", encoding="utf-8")
        (self.dir / "extra").write_text(f"sha256:{'0' * 64}  c.exe\n", encoding="utf-8")
        code, said, _ = self.run_it()
        self.assertEqual(code, 1)
        self.assertIn("Do not publish it", said)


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

    def test_only_github_s_own_programs_run_where_a_release_is_written(self):
        for name in ("release.yml", "add-to-release.yml"):
            for job in re.split(r"(?m)^  (?=[a-z_]+:$)", self.text(f"workflows/{name}")):
                if "contents: write" in job:
                    for used in re.findall(r"uses: (\S+)", job):
                        self.assertTrue(used.startswith("actions/"), f"{name}: {used}")

    def test_signing_tools_do_not_come_from_a_cache(self):
        for step in re.split(r"(?m)^    - name: ", self.text("actions/package/windows/action.yml")):
            if "azure/artifact-signing-action" in step:
                self.assertIn("cache-dependencies: false", step)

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

    def test_a_mac_builds_a_release_and_nothing_else(self):
        def jobs(name):
            parts = re.split(r"(?m)^  (?=[a-z_]+:$)", self.text(f"workflows/{name}").split("\njobs:\n")[1])
            return {part.split(":", 1)[0]: part for part in parts if part.strip()}

        build = jobs("build.yml")
        self.assertIn("artifact-name: Linux", build["test"])
        self.assertIn("artifact-name: Windows-MSVC", build["test"])
        # GitHub seldom has a Mac free: only who asks for one waits for it, and no tests and no release do
        self.assertEqual({name for name, job in build.items() if "macos-26" in job}, {"macos"})
        self.assertNotIn("github.ref_type", build["macos"])
        self.assertIn("inputs.for-release != '' || inputs.with-mac || inputs.only-mac", build["macos"])
        for name in ("linux", "windows", "scripts", "take", "test"):
            self.assertIn("!inputs.only-mac", build[name], name)
        release = self.text("workflows/release.yml")
        self.assertNotIn("only-mac", release)
        self.assertNotIn("with-mac", release)
        # The same tag starts the run that adds the Mac download
        adds = self.text("workflows/add-to-release.yml")
        self.assertRegex(adds, r"(?m)^  push:\n    tags:$")
        self.assertIn("only-mac: ${{ github.event_name == 'push' }}", adds)
        # What publishes waits for the whole build, with the Windows and Linux tests, and none of them may fail
        for name, build_job, publish in (("release.yml", "build_release", "create_release"), ("add-to-release.yml", "build", "publish")):
            given = jobs(name)
            self.assertNotIn("macos-26", self.text(f"workflows/{name}"))
            self.assertIn("build.yml", given[build_job])
            self.assertRegex(given[publish], rf"(?m)^    needs: {build_job}$")
            self.assertNotRegex(given[publish], r"(?m)^    if:")
        for name in ("build.yml", "test-one.yml", "release.yml", "add-to-release.yml"):
            self.assertNotIn("continue-on-error", self.text(f"workflows/{name}"), name)

    def test_a_release_is_compiled_from_scratch(self):
        self.assertIn("from-scratch: ${{ github.ref_type == 'tag' || inputs.for-release != '' }}", self.text("workflows/build-one.yml"))
        setup = self.text("actions/setup-dependencies/action.yml")
        for step in re.split(r"(?m)^    - name: ", setup):
            if "actions/cache" in step:
                self.assertIn("inputs.from-scratch != 'true'", step)


if __name__ == "__main__":
    unittest.main()
