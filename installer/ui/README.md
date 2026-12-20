# installer/ui: the page inside the installer

Plain HTML, CSS and JavaScript, no framework and no build step. The program (`installer/host/`) embeds this
folder as it is and shows `index.html` in WebView2. The art direction is in `DESIGN.md`.

| File | What it is |
|---|---|
| `index.html`, `boot.js` | The window's markup; `boot.js` sets the look before the first paint. |
| `style.css` | Every colour, size and motion. The launcher's tokens. |
| `words.js` | Every word the page says, in one place. |
| `portal.js` | The portal: the site's shader, whose frame shows progress. |
| `app.js` | The bridge and every screen. |
| `fonts/`, `art/`, `sound/` | Anton, Inter and JetBrains Mono (OFL), the portal stills, the finish sound. About 90 KB together. |
| `dev/` | The stand-in host and review tools. Never loaded by the program; leave it out of the bundle. |

## Running it without the program

Open `index.html` in Edge or Chrome, straight from disk or served:

```
python -m http.server 8740 --bind 127.0.0.1
```

With no `window.chrome.webview`, the page loads `dev/host.js`, which plays the program with a fake engine and
puts a picker beside the window: every screen of every mode, dark and light, reduced motion, high contrast,
accents, and the small window size. `?bare=1` drops the picker so the page fills the browser as it fills the
real window.

- `python dev/shots.py <folder>` takes a screenshot of every screen in both looks with headless Edge
  (`--extra` adds contrast, accents, reduced motion and the small size; `--scale 2` for 200%).
- `python dev/stills.py` renders `art/portal-*.png` from `portal.js`. Run it after changing the shader: the
  still is what shows until the live portal is ready, so they must be the same pixels.

## What the program does for the page

### The window

- **800 × 520 DIPs**, frameless, not resizable, no maximize. Clamp to the monitor's work area; the page lays
  out down to **640 × 440**.
- **Round corners and the system shadow on Windows 11**: `DwmSetWindowAttribute(DWMWA_WINDOW_CORNER_PREFERENCE,
  DWMWCP_ROUND)`, and keep the DWM border and shadow (extend the frame by one pixel, or keep `WS_THICKFRAME`
  and answer `WM_NCCALCSIZE` with the whole window as client area). The page draws square to every edge.
- **No white flash**: set `DefaultBackgroundColor` to `#0b0911` in the dark look and `#f3f0f8` in the light
  one before navigating, and keep the window hidden until `NavigationCompleted` (the first paint already has
  the portal in it).
- **Launcher updates** are `PortalUpdate.exe`'s own native window, not this page: its spec is at the end of
  `DESIGN.md`.
- **Dragging**: the page posts `{type: "drag"}` on a press in its title bar. Answer with `ReleaseCapture()`
  and `SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0)`. The title bar also carries CSS `app-region: drag`;
  if you turn on `IsNonClientRegionSupportEnabled`, WebView2 drags it itself and the page's message never
  comes.
- **WebView2 settings**: browser accelerator keys off, the default context menu off, zoom off (the page
  handles scale itself), the status bar off, dev tools off in release builds. Serve the folder with
  `SetVirtualHostNameToFolderMapping` (for example `https://installer.portal/`) rather than `file://`.
- **Scale**: nothing to do. The page lays out in DIPs and snaps the pixel art to whole device pixels at any
  `devicePixelRatio`.

### The bridge

The page posts plain objects (`chrome.webview.postMessage(obj)`): read them with `get_WebMessageAsJson`.
Answer with `PostWebMessageAsJson`. Everything in the contract (`tools/dev/INSTALLER.md`, "The bridge") is
used as written, including `system` sent again on any change (the page restyles live), `running`, `closing`
(the page asks "Stop now?", and on yes posts `cancel`, then `close` once the `cancelled` error comes back),
`option {key: "dir"}` for a typed folder, `option {key: "mode"}` before `start` on the modify screen,
`done.action` (`change` for a change of version) and `opened`. The page also needs these, which are not in
the contract yet:

| What | Why |
|---|---|
| `hello.system.sounds`: false when the Windows sound scheme is No Sounds or the default output is muted | The one sound on finish stays off then. |
| `hello.system.accent`: Portal's accent when the launcher has one, else leave it out | The page falls back to violet. The installer doesn't read the data folder, so the launcher would mirror its accent to `HKCU\Software\PortalLauncher\Accent`. |
| `hello.system.reducedMotion` from `SPI_GETCLIENTAREAANIMATION`, `highContrast` from `SPI_GETHIGHCONTRAST` | The page also honours `prefers-reduced-motion` and `forced-colors` itself. |
| a `folder` message right after `hello`, for the default folder | So the free space shows without a press. |
| `start {action, version}`, `action` one of `install`, `update`, `version`, `repair`, `uninstall` | One message starts every kind of work. `version` is the target. |
| after `cancel`, an `error` with code `cancelled` | The page goes back to where it was, and says nothing changed. |
| `error.code` from this list where it fits: `offline`, `space`, `running`, `checksum`, `server`, `folder`, `cancelled` | Each has its own screen and words. Others show the engine's `message`. `retry: true` on `checksum` makes the page start again (three times) from where the stage stopped. |
| `progress.phase` as the engine's names (`Resolving`, `Scanning`, `Downloading`, `Verifying`, `Applying`, `Done`) | Any case. |
| `launch {safeMode: true}` from **Open in safe mode**: start `PortalLauncher.exe --safe-mode` | The main way on from **Portal didn't open**. |
| `opened {state: "open"}` as soon as Portal's window is up, as well as the problem states | The page closes the window then (it posts `close`), so Done hands over to Portal instead of waiting. |
| `progress.filesDone` and `progress.filesTotal`: files fetched so far and to fetch while downloading, files gone and to remove while removing | The plan line counts them (*212 of 415 files downloaded*); removing says how many are left. Without them the page shows the plan's totals. |
| `--not-opened <state> [--code <code>] [--doing "<text>"]` on the command line, from `PortalUpdate.exe` | Start on **Portal didn't open**: send `hello` with the usual mode, then `opened {state, code, doing}` from those arguments. The page takes an `opened` problem that comes before any launch of its own and goes straight there (not during work). |

### Opening things

`launch` starts `PortalLauncher.exe` from the install folder, as the user. The portal opens and *Opening
Portal* pulses until `opened` comes: on `open` the page posts `close`; on `stuck`, `crashed` or `starting` it
shows **Portal didn't open** (`doing` reads after "while", `code` sits behind Details). **Try again** posts
`launch` again, and **Get help** posts `open` with the help page. `open {url}` only ever carries `https://portallauncher.com/…` or
`https://github.com/Portal-Launcher/PortalLauncher/…`; refuse anything else.
