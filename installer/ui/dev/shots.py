"""Screenshots of every screen, in both looks, for a review round.

    python dev/shots.py <out-folder> [--scale 1.5] [--only welcome,options] [--look dark|light] [--extra] [--size 640x440]

Each shot is the page alone at the window's size (bare=1), as the program shows it, with the stand-in
host jumping to the screen and holding progress still where it moves.

It fails (exit 1) when a list holds more than its room shows without saying so: the stand-in host marks
the page (data-overflow) and this reads it back from the page's DOM. Headless Edge hides scrollbars, so a
list cut off without a fade would otherwise pass unseen.
"""
import re
import argparse, os, pathlib, subprocess, tempfile
from concurrent.futures import ThreadPoolExecutor

ui = pathlib.Path(__file__).resolve().parent.parent
edge = pathlib.Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft/Edge/Application/msedge.exe"

# name, query, virtual milliseconds to run before the shot
SHOTS = [
    ("01-welcome", "s=install", 2500),
    ("02-options", "s=install&at=options", 3000),
    ("03-versions", "s=install&at=versions", 3500),
    ("04-versions-older", "s=install&at=versions-old", 3500),
    ("05-versions-pre", "s=install&at=versions-pre", 4000),
    ("06-installing", "s=install&at=work&freeze=42", 9000),
    ("07-installing-slow", "s=install-slow&at=work&freeze=18", 15000),
    ("08-installing-retry", "s=install-checksum&at=work&freeze=70", 12000),
    ("09-stop", "s=install&at=stop&freeze=30", 9000),
    ("10-ready", "s=install&at=done", 17500),
    ("12-update", "s=update", 3000),
    ("13-updating", "s=update&at=work&freeze=64", 5000),
    ("14-updated", "s=update&at=done", 7000),
    ("15-up-to-date", "s=current", 3000),
    ("16-close-portal", "s=update-running&at=work", 7000),
    ("17-modify", "s=modify", 3000),
    ("18-change-version", "s=modify&at=versions-old", 4000),
    ("19-changed-version", "s=modify&at=version-done", 9000),
    ("20-repairing", "s=repair&freeze=30", 4000),
    ("21-repaired", "s=repair", 9000),
    ("22-all-good", "s=repair-clean", 8000),
    ("23-remove", "s=uninstall", 2500),
    ("24-removing", "s=uninstall&at=work&freeze=55", 5000),
    ("25-removed", "s=uninstall&at=done", 7000),
    ("26-remove-portal-open", "s=uninstall-running&at=work", 5000),
    ("27-offline", "s=install-offline&at=offline", 3500),
    ("28-no-space", "s=install-space&at=work", 4000),
    ("29-failed", "s=install-fail&at=work", 20000),
    ("30-opening", "s=current&at=launch-hold", 3500),
    ("31-didnt-open-stuck", "s=open-stuck&at=launch", 7000),
    ("32-didnt-open-crashed", "s=open-crashed&at=launch", 7000),
    ("33-didnt-open-slow", "s=open-slow&at=launch", 7000),
]
# much longer and much shorter content than today: the page is built into an installer that lasts years
CONTENT = [
    ("L1-update-long", "s=update&data=long", 3500),
    ("L2-versions-long", "s=install&at=versions&data=long", 4000),
    ("L3-options-long", "s=install&at=options&data=long", 3500),
    ("L4-modify-long", "s=modify&data=long", 3500),
    ("L5-didnt-open-long", "s=open-stuck&at=launch&data=long", 7000),
    ("L6-installing-long", "s=install&at=work&freeze=42&data=long", 9000),
    ("S1-update-short", "s=update&data=short", 3500),
    ("S2-versions-short", "s=install&at=versions&data=short", 4000),
    ("D4-not-opened-flag", "s=open-crashed&at=not-opened", 4000),
    ("D1-didnt-open-german", "s=open-stuck&at=launch&lang=de", 7000),
    ("D2-failed-german", "s=install-fail&at=work&lang=de", 20000),
    ("D3-options-german", "s=install&at=options&lang=de", 3500),
]
EXTRA = [
    ("x-welcome-reduced", "s=install&motion=reduce", 2500),
    ("x-options-contrast", "s=install&at=options&contrast=more", 3000),
    ("x-installing-contrast", "s=install&at=work&freeze=42&contrast=more", 9000),
    ("x-update-blue", "s=update&accent=3d8fe0", 3000),
    ("x-options-orange", "s=install&at=options&accent=ff9f43", 3000),
    ("x-welcome-small", "s=install&size=640x440", 2500),
    ("x-versions-small", "s=install&at=versions-old&size=640x440", 3500),
    ("x-installing-small", "s=install&at=work&freeze=42&size=640x440", 9000),
]


def shot(out, name, query, budget, look, scale, at=""):
    size = at.replace("x", ",") if at else "800,520"
    if at and "size=" not in query:
        query += "&size=" + at
    for part in query.split("&"):
        if part.startswith("size="):
            size = part[5:].replace("x", ",")
    path = out / f"{name}-{look}.png"
    url = (ui / "index.html").as_uri() + f"?bare=1&shot=1&gl=soft&theme={look}&{query}"
    flag = ""
    for attempt in range(2):  # headless Edge now and then hangs on start: once more, then move on
        try:
            r = subprocess.run(cmd(name, look, size, scale, budget, path, url), capture_output=True, check=False, timeout=90)
            m = re.search(rb'data-overflow="([^"]*)"', r.stdout or b"")
            flag = m.group(1).decode() if m else ""
            break
        except subprocess.TimeoutExpired:
            pass
    return path, flag


def cmd(name, look, size, scale, budget, path, url):
    return [str(edge), "--headless=new", f"--user-data-dir={tempfile.gettempdir()}/portal-ui-shots-{name}-{look}",
         "--no-first-run", "--hide-scrollbars", "--use-angle=swiftshader", "--enable-unsafe-swiftshader",
         "--allow-file-access-from-files", "--autoplay-policy=user-gesture-required",
         f"--force-device-scale-factor={scale}", f"--window-size={size}",
         f"--virtual-time-budget={budget}", f"--screenshot={path}", "--dump-dom", url]


def main():
    a = argparse.ArgumentParser()
    a.add_argument("out")
    a.add_argument("--scale", default="1")
    a.add_argument("--only", default="")
    a.add_argument("--size", default="")
    a.add_argument("--look", default="dark,light")
    a.add_argument("--extra", action="store_true")
    o = a.parse_args()
    out = pathlib.Path(o.out)
    out.mkdir(parents=True, exist_ok=True)
    todo = SHOTS + (EXTRA + CONTENT if o.extra else [])
    if o.only:
        keep = o.only.split(",")
        todo = [s for s in todo if any(k in s[0] for k in keep)]
    jobs = [(n, q, b, look) for n, q, b in todo for look in o.look.split(",")]
    bad = []
    with ThreadPoolExecutor(6) as pool:
        for p, flag in pool.map(lambda j: shot(out, *j, o.scale, o.size), jobs):
            print(p.name, p.stat().st_size if p.exists() else "missing", ("OVERFLOW " + flag) if flag else "")
            if flag:
                bad.append(f"{p.name}: {flag}")
    if bad:
        print("\nLists with more than their room shows:\n  " + "\n  ".join(bad))
        raise SystemExit(1)


if __name__ == "__main__":
    main()
