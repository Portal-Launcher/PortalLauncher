"""Renders art/portal-dark.png and art/portal-light.png from portal.js with headless Edge.

The still is what the window shows from its first paint until the live portal is ready, so it is drawn by
the same shader: run this after changing portal.js.
"""
import base64, html, json, os, pathlib, re, subprocess, tempfile

ui = pathlib.Path(__file__).resolve().parent.parent
edge = pathlib.Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft/Edge/Application/msedge.exe"
dom = subprocess.run(
    [str(edge), "--headless=new", f"--user-data-dir={tempfile.gettempdir()}/portal-ui-edge", "--no-first-run",
     "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--allow-file-access-from-files",
     "--virtual-time-budget=4000", "--dump-dom", (ui / "dev/stills.html").as_uri()],
    capture_output=True, text=True, check=True).stdout
out = json.loads(html.unescape(re.search(r'<pre id="out">(.*?)</pre>', dom, re.S).group(1)))
if "error" in out:
    raise SystemExit(out["error"])
for look in ("dark", "light"):
    path = ui / f"art/portal-{look}.png"
    path.write_bytes(base64.b64decode(out[look].split(",", 1)[1]))
    print(path.relative_to(ui), path.stat().st_size, "bytes")
