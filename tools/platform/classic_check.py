"""Settings' classic window switch and the way back, in the packaged Portal."""
import argparse, csv, io, json, os, re, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import portal_check as P

WIN = P.WINDOWS
STEPS = """
    property int classicAt: 0
    function classicFind(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        const kids = item.children
        for (let i = 0; kids && i < kids.length; i++) {
            const hit = classicFind(kids[i], name)
            if (hit) return hit
        }
        return null
    }
    function classicRoot() { let r = main; while (r.parent) r = r.parent; return r }
    function classicState(what) {
        const c = window.classicFind(classicRoot(), "uiStyleChoice"), b = window.classicFind(classicRoot(), "uiStyleCancel")
        console.warn("CLASSIC " + what + ": thumb=" + (c ? c.value : "?") + " stored=" + Settings.more.uiStyle + " waits=" + JSON.stringify(Settings.more.restartKeys) + " cancel=" + (b ? b.visible + " " + b.text : "none"))
    }
    Timer {
        interval: 1000; running: true; repeat: true
        onTriggered: {
            const at = window.classicAt++
            const c = window.classicFind(window.classicRoot(), "uiStyleChoice")
            if (at === 2) {
                main.go("settings", { section: "appearance" })
            } else if (at === 6) {
                window.classicState("page open")
                c.picked("prism")
            } else if (at === 9) {
                window.classicState("asked")
                const found = []
                window.classicTexts(window.classicRoot(), found)
                console.warn("CLASSIC texts " + JSON.stringify(found))
            } else if (at === 25) {
                window.classicState("time ran out")
                c.picked("prism")
            } else if (at === 28) {
                window.classicState("asked again")
                const b = window.classicFind(window.classicRoot(), "uiStyleConfirm")
                console.warn("CLASSIC confirm " + (b ? b.visible + " " + b.text : "missing"))
                if (b) b.clicked()
            }
        }
    }
    function classicTexts(item, out) {
        if (!item || item.visible === false) return
        if (item.text !== undefined && /prism|UI style|starts again|next time Portal/i.test(String(item.text)))
            out.push(String(item.text) + (item.truncated === true ? " [CUT]" : ""))
        const kids = item.children
        for (let i = 0; kids && i < kids.length; i++) classicTexts(kids[i], out)
    }
"""


started = []


def procs(data):
    for p in started: p.poll()  # an ended child nobody asked about still counts as running
    if WIN:
        out = subprocess.run(["powershell", "-NoProfile", "-Command",
                              "Get-CimInstance Win32_Process -Filter \"Name='portallauncher.exe'\" | ForEach-Object { \"$($_.ProcessId) $($_.CommandLine)\" }"],
                             capture_output=True, text=True).stdout
    else:
        out = subprocess.run(["ps", "-axww", "-o", "pid=,args="], capture_output=True, text=True).stdout
    found = []
    for line in out.splitlines():
        pid, _, args = line.strip().partition(" ")
        if pid.isdigit() and "portallauncher" in args and os.path.basename(os.path.dirname(data)) in args and "python" not in args and "QtWebEngine" not in args:
            found.append((int(pid), args))
    return found


def log(data):
    return P.read(os.path.join(data, "logs", "PortalLauncher-0.log"))


def before(data):
    return P.read(os.path.join(data, "logs", "PortalLauncher-1.log")) + log(data)


def setting(data):
    m = re.search(r"^ClassicInterface=(.*)$", P.read(os.path.join(data, "portallauncher.cfg")), re.M)
    return m.group(1).strip() if m else "(not written)"


def windows_of(pid):
    if WIN:
        import ctypes
        from ctypes import wintypes
        u = ctypes.windll.user32
        got = []
        @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        def each(h, _):
            p = wintypes.DWORD()
            u.GetWindowThreadProcessId(h, ctypes.byref(p))
            if p.value == pid and u.IsWindowVisible(h):
                t = ctypes.create_unicode_buffer(256); u.GetWindowTextW(h, t, 256)
                c = ctypes.create_unicode_buffer(256); u.GetClassNameW(h, c, 256)
                r = wintypes.RECT(); u.GetWindowRect(h, ctypes.byref(r))
                got.append((h, "%s [%s] %dx%d" % (t.value, c.value, r.right - r.left, r.bottom - r.top)))
            return True
        u.EnumWindows(each, 0)
        return [g for g in got if g[1].strip() and not g[1].startswith(" [")]
    ids = subprocess.run(["xdotool", "search", "--onlyvisible", "--pid", str(pid)], capture_output=True, text=True).stdout.split()
    out = []
    for i in ids:
        name = subprocess.run(["xdotool", "getwindowname", i], capture_output=True, text=True).stdout.strip()
        geo = subprocess.run(["xdotool", "getwindowgeometry", i], capture_output=True, text=True).stdout.split("Geometry:")[-1].strip()
        if name:
            out.append((i, "%s %s" % (name, geo)))
    return out


def until(what, limit, test):
    end = time.time() + limit
    while time.time() < end:
        got = test()
        if got:
            return got
        time.sleep(1)
    print("FAIL: waited %d s for %s" % (limit, what), flush=True)
    return None


def ocr(path):
    subprocess.run(["import", "-window", "root", path], check=True)
    big = path[:-4] + "-big.png"
    subprocess.run(["convert", path, "-resize", "300%", "-colorspace", "Gray", big], check=True)
    out = subprocess.run(["tesseract", big, "-", "--psm", "11", "tsv"], capture_output=True, text=True).stdout
    rows = [r for r in csv.DictReader(io.StringIO(out), delimiter="\t", quoting=csv.QUOTE_NONE) if (r.get("text") or "").strip()]
    return [(r["text"], int(r["left"]) // 3, int(r["top"]) // 3, int(r["width"]) // 3, int(r["height"]) // 3) for r in rows]


def keys(hwnd, *names):
    if not WIN:
        subprocess.run(["xdotool", "windowactivate", "--sync", str(hwnd)], capture_output=True)
        for n in names:
            subprocess.run(["xdotool", "key", n]); time.sleep(0.7)
        return
    import ctypes
    u = ctypes.windll.user32
    code = {"alt": 0x12, "v": 0x56, "Down": 0x28, "Right": 0x27, "Return": 0x0D}
    u.ShowWindow(hwnd, 9); u.keybd_event(0x12, 0, 0, 0); u.SetForegroundWindow(hwnd); u.keybd_event(0x12, 0, 2, 0); time.sleep(1)
    print("foreground is ours:", u.GetForegroundWindow() == hwnd, flush=True)
    for n in names:
        parts = [code[p] for p in n.split("+")]
        for k in parts: u.keybd_event(k, 0, 0, 0)
        for k in reversed(parts): u.keybd_event(k, 0, 2, 0)
        time.sleep(0.8)


def pick_portal(pid, win, data, out, name):
    if not WIN:
        words = ocr(os.path.join(out, name + ".png"))
        print("on screen:", " ".join(w[0] for w in words)[:1200], flush=True)
        for a, b in zip(words, words[1:]):
            if b[0].startswith("Style"): print("toolbar row:", [(w[0], w[1]) for w in words if abs(w[2] - b[2]) < 14])
            if b[0].startswith("Style") and abs(a[2] - b[2]) < 12:
                print("toolbar button", a, b, flush=True)
                subprocess.run(["xdotool", "mousemove", str(b[1] + b[3] // 2), str(b[2] + b[4] // 2), "click", "1"])
                time.sleep(1)
                print("menu:", " ".join(w[0] for w in ocr(os.path.join(out, name + "-menu.png")))[:1200], flush=True)
                for k in ("Down", "Return"):
                    subprocess.run(["xdotool", "key", k]); time.sleep(0.7)
                break
        else:
            print("the button was not read, going through the View menu", flush=True)
            keys(win[0][0], "alt", "alt+v", "Down", "Right", "Return")
        print("asks:", " ".join(w[0] for w in ocr(os.path.join(out, name + "-asks.png")))[:1200], flush=True)
    else:
        keys(win[0][0], "alt+v", "Down", "Right", "Return")
        print("asks:", [w[1] for w in windows_of(pid)], flush=True)


def press_new_look(pid, data, out, name):
    win = until("a classic window", 60, lambda: windows_of(pid))
    if not win:
        return False
    time.sleep(4)
    win = windows_of(pid)
    print("windows:", [w[1] for w in win], flush=True)
    before = len(win)
    pick_portal(pid, win, data, out, name + "1")
    asked = len(windows_of(pid)) > before
    print("a question came up:", asked, flush=True)
    time.sleep(17)
    print("after the countdown:", [w[1] for w in windows_of(pid)], "still running:", any(p[0] == pid for p in procs(data)), "setting:", setting(data), flush=True)
    if not asked or len(windows_of(pid)) != before or not any(p[0] == pid for p in procs(data)):
        print("FAIL: the countdown"); return False
    pick_portal(pid, win, data, out, name + "2")
    if not WIN:
        subprocess.run(["xdotool", "key", "Return"])
    else:
        import ctypes
        u = ctypes.windll.user32
        u.keybd_event(0x0D, 0, 0, 0); u.keybd_event(0x0D, 0, 2, 0)
    return True


def back(pid, data, out, name):
    if not press_new_look(pid, data, out, name):
        return False
    after = until("Portal to come back", 90, lambda: [p for p in procs(data) if p[0] != pid and "restarted-from " + str(pid) in p[1]] if not WIN
                  else [p for p in procs(data) if p[0] != pid])
    if not after:
        return False
    print("started:", after[0][1][-160:], flush=True)
    drew = until("the new window's first frame", 120, lambda: "<> Shell: first frame." in log(data))
    ok = bool(drew) and setting(data) != "true" and "--classic" not in after[0][1] and not any(p[0] == pid for p in procs(data))
    print("back in the new window:", bool(drew), "setting:", setting(data), "old one gone:", not any(p[0] == pid for p in procs(data)), flush=True)
    return ok


def main():
    a = argparse.ArgumentParser(); a.add_argument("--portal"); a.add_argument("--qml"); a.add_argument("--out"); a.add_argument("--work")
    args = a.parse_args(); os.makedirs(args.out, exist_ok=True); bad = 0

    print("=== from Settings to the classic window and back", flush=True)
    data = os.path.join(args.work, "clsw-one", "data"); P.make_data(data, "en_US"); P.make_instance(data, "one", "Aurora Valley", "1.21.1")
    if WIN:  # its menu bar takes keys, where the toolbar wants a mouse
        cfg = os.path.join(data, "portallauncher.cfg"); P.write(cfg, P.read(cfg) + "MenuBarInsteadOfToolBar=true\n")
    qml = os.path.join(args.work, "clsw-one", "qml"); shutil.copytree(args.qml, qml); P.add_to_window(qml, STEPS)
    portal = P.Portal(args.portal, data, args.out, "one", {"PORTAL_QML_DIR": qml})
    print("opened:", portal.open() or "new window", flush=True)
    started.append(portal.process)
    first = procs(data); print("running:", first, flush=True)
    seen = until("the restart", 60, lambda: "CLASSIC confirm" in before(data) or "CLASSIC confirm" in portal.said())
    for line in (portal.said() if not WIN else before(data)).splitlines():
        if "CLASSIC " in line: print(line[line.index("CLASSIC "):], flush=True)
    olds = {p[0] for p in first}
    again = until("Portal to start again", 60, lambda: [p for p in procs(data) if p[0] not in olds and not any(q[0] in olds for q in procs(data))])
    if again:
        P.write_qmldir(os.path.join(qml, "Portal")); shutil.copy(os.path.join(args.qml, "Portal", "shell", "AppWindow.qml"), os.path.join(qml, "Portal", "shell", "AppWindow.qml"))
        time.sleep(12)
        again = procs(data)
        classic = "<> Shell: first frame." not in log(data)
        print("started again:", [p[1][-160:] for p in again], "classic:", classic, "setting:", setting(data), flush=True)
        if not classic:
            for n in range(4):
                f = os.path.join(data, "logs", "PortalLauncher-%d.log" % n)
                if os.path.exists(f):
                    print("--", f, time.ctime(os.path.getmtime(f)))
                    for line in P.read(f).splitlines():
                        if re.search(r"<> |classic|Shell|restart|Loading instances|crash|safe", line, re.I): print("   ", line[:200])
            print("windows now:", [windows_of(p[0]) for p in again])
            print("its console:", [l[:200] for l in portal.said().splitlines() if "first frame" in l or "Loading" in l])
            classic = bool(windows_of(again[-1][0])) and "2.3.2" in str(windows_of(again[-1][0]))
        good = classic and setting(data) == "true" and "using the classic window" not in log(data)
        if not good: bad += 1; print("FAIL: not the classic window")
        elif not back(again[-1][0], data, args.out, "one"): bad += 1; print("FAIL: no way back")
    else: bad += 1
    for p in procs(data): P.os.kill(p[0], 15)
    time.sleep(3)

    print("=== started with --classic, then back", flush=True)
    env = dict(portal.env); env.pop("PORTAL_QML_DIR", None)
    started.append(subprocess.Popen([args.portal, "-d", data, "--classic"], env=env, stdout=open(os.path.join(args.out, "two.log"), "w"), stderr=subprocess.STDOUT))
    time.sleep(20)
    run = procs(data); print("running:", run, "setting:", setting(data), flush=True)
    if not run or not back(run[-1][0], data, args.out, "two"): bad += 1; print("FAIL: no way back from --classic")
    for p in procs(data): P.os.kill(p[0], 15)
    print("RESULT", "failed %d" % bad if bad else "all good", flush=True)
    sys.exit(1 if bad else 0)


main()
