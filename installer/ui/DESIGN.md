# Portal Installer: art direction

The installer is the first minute of Portal. Somebody pressed **Download for Windows** under the words
**STEP THROUGH.** on portallauncher.com, and the window that opens carries on from that page: the same
portal, the same words set in the same type, the same violet. When they open Portal afterwards the launcher's
own setup starts with the same portal again. Three places, one thing.

It is calm, exact and quick. It says what it is doing in plain words, with real numbers, and it never makes
anybody wait for an animation.

## What we take from the best, and what we don't

| | We take | We leave |
|---|---|---|
| **macOS installers** | One clear way through. The size and the place it goes, said plainly before anything happens. A summary at the end that tells you what changed. | The licence wall, the step list down the side, "The installation was successful." |
| **Steam** | Updates that just happen. Bytes and speed shown honestly while they do. | The cramped grey wizard, and a bootstrapper that vanishes without a word. |
| **Battle.net** | The install is a moment with its own art, and the numbers stay readable on top of it. | The sign-in wall before anything, the ads, the second and third windows. |
| **Riot client** | A frameless window that is the brand from its first frame. One big button. | Video backgrounds that cost a GPU and a hundred megabytes; spinners with no numbers. |
| **Arc** | The installer is a piece of motion design; the product's character starts before the product. | Animation you have to sit through. Here nothing waits for motion. |
| **Raycast** | Dark, precise type, quiet confidence, everything reachable from the keyboard. | Labels that teach shortcuts. Portal shows none, anywhere. |
| **Xbox app** | Big type for the one thing that matters on a screen, and plain states: ready, up to date, updating. | Progress hidden in a corner, and settings five pages deep. |

## The window

- **800 × 520** DIPs, frameless, not resizable, centred on the screen it opens on. The page lays out from
  **640 × 440** up, so a small or very scaled screen still works: the host clamps the window to the work
  area and the page fits what it gets.
- **Windows 11 shape.** The host asks DWM for round corners (`DWMWCP_ROUND`) and keeps the system's border and
  shadow. The page draws square to the edge and never rounds its own corners, so nothing shows outside the
  curve. On Windows 10 the window is square, as every Windows 10 window is.
- **Its own title bar**, 44 px: the Portal mark and the word Portal on the left, minimize and close on the right
  in the Windows 11 sizes (46 px wide), close turning Windows red on hover. No maximize: an installer has
  nothing to fill a screen with. The rest of the bar drags the window.
- **No white flash.** The host sets WebView2's background to the window colour (`#0b0911` dark, `#f3f0f8`
  light) before the page paints, and the page's first paint already has the portal in it as a still picture.
- **Launcher updates are not this window.** `PortalUpdate.exe` applies them with a small native window of its
  own, specified at the end of this file.

## Made to last

The page is built into an installer that stays the same file, byte for byte, for years. So it is designed
once:

- **No word or picture names a version, a size or a date.** Every version, note, size, count and date comes
  from the data the program sends. The welcome line says what Portal is, not how long it takes.
- **Everything holds up with much longer or much shorter data than today.** Headings that carry a version
  shrink to fit the column instead of spilling. Version names ellipsize in the list; notes keep to one line,
  two for the chosen one. A list of three versions and a list of three hundred look as deliberate. What's new
  shows whole points only, as many as fit, and **All notes** has the rest; a release with no notes says so. A
  folder of any length reads from its end, where its name is. Counts are written the reader's way (12,345).
  `dev/host.js` has `&data=long` and `&data=short` to check every screen against both.
- **The look follows the system live.** When the program sends `system` again (the theme, accent, motion,
  contrast, scale or language changed), the page restyles in place, with no reload and no lost step.

## Composition

The site's hero, turned into a window: words on the left, the portal on the right.

- **The column** is 420 px wide, 48 px from the left edge. Every screen is three parts in it: a head (a small
  mono line, a heading, one sentence), a body that takes the room left, and the actions.
- **The actions sit in the same place on every screen**, the bottom of the column, primary first. Your hand
  learns where the next step is, and it is always there: Install, Update, Open Portal, Try again, Keep Portal.
- **Big moments are bottom-heavy.** Welcome, done and up to date set their heading low and large, right above
  the button, like the site. So do the waits and the stops (offline, not enough space, close Portal, that
  didn't work, Portal didn't open, remove): what happened and the way on sit together above the buttons,
  with the room above them. Screens with choices set the heading at the top and smaller, and give the body
  the room.
- **A quiet button first in the row** (Cancel, Not now, Close) lines its words up with the column; its hover
  plate reaches out to the left of it.
- **Nothing jumps while it works.** The working screen keeps one note's room above the buttons. A slow line,
  a file fetched again, or the question "Stop now?" takes that room, so the figure and bar never move.
- **Lists that scroll fade** at the edge where more is waiting, keep the chosen version and the one above it
  in sight, and say under them how many sit out of view (*↑ 2 newer · ↓ 4 older*, which scroll there). Every
  version row has one shape; only the chosen one opens to its notes.
- **Notes from the data are set like ours.** A version row shows whole sentences only: the notes' opening
  sentences, then each point's bold title, as many as two lines hold (four for a single version). A sentence
  is never cut, and an ellipsis never follows a stop. Asides to the reader (*New here?*) are left out. Names
  never break across lines (*Minecraft: Java Edition*, *Portal 2.2.0*, *drive C*), a paragraph never ends on
  one short word alone, and only long words hyphenate.
- **One version is a page, not a list of one.** It sits low like the other big moments, shows more of its
  notes, and says where older versions will appear.
- **Actions keep to the column.** A row too long for it (a longer language) stacks, each action still
  starting where text starts.
- **Work holds still.** The figure sits at one height whatever is being done; the plan line counts files as
  they come. Removing drains: the figure counts what's left, and the bar and the frame empty together.
- **Options use one family**: a switch for anything on or off, words (*Change*) for anything that opens
  somewhere else.
- **Options fit whole** at the full window size: the version on one line (its value before *Change*), rows
  with nothing under the name 40 px. In a smaller window the rows scroll like the versions: whole rows, a
  fade where more waits, no scrollbar. `dev/shots.py` fails if a list holds more than it shows without saying
  so.
- **The portal keeps its distance**: 24 px from the column (16 in a window 720 px wide or less, so its art stays
  at 3 px a cell), and its glow never reaches into the words.
- **Hold to remove** drains a quarter of the frame as the button fills, without the working edge; removing
  then carries on from there at once, the frame covering the rest as the files go.
- **The portal stays put.** It sits in the middle of the space to the right of the column, and it never moves
  between screens. Only the column changes. What changes on the portal is its state (below).
- **Sparks** drift across the whole window and are pulled into the portal, and they keep out of the column,
  so nothing ever crosses the words.

## The portal

The launcher's portal (`launcher/qml/Portal/shaders/vortex.frag`) as the website draws it
(`portal-web/src/js/vortex.glsl`): one fragment per art pixel, scaled up with crisp edges. Its frame is twelve
blocks, the way the website's year story draws it, and that is what makes it more than decoration here:

- **Idle.** Every block lit, the vortex turning, sparks falling in. The same picture as the site.
- **Working.** On **Install** the frame drains to dead stone in a quarter second, with no light on it at all,
  and the swirl dims. Then the blocks light one by one, clockwise from the top, as the work goes: the frame *is* the progress, and the bar beside it says
  the same thing in numbers. The swirl gathers strength with it.
- **Done.** The last block lands, the whole frame flashes once from the top round (about 900 ms in all, so it
  reads as meant), on the same frame as the chime; the swirl surges to 115% of full strength and settles over
  400 ms, and burns on with a white eye. The flash keeps the stone's grain: darker stone takes less of it. The
  words arrive in turn once the working screen has gone: eyebrow at 70 ms, title at 130, the line at 190 and
  the buttons at 230, each rising 10 px over 240 ms. In the light look the flash is the
  cracks' hot magenta, not white or pale violet, which on a pale ground read as the frame emptying.
- **Working blocks.** Only while working or removing, a lit block has a bright outer edge (ramp 4 to 5), so the
  filled part of the frame reads as one bright arc, and a block not yet lit is flat stone, its shape still
  there: a step above the window in the dark look, so the frame keeps its outline; in the light one the bar's
  empty track, its seams a shade deeper, never dark. The edge comes and
  goes over a quarter second; resting, the portal is the site's picture. Under the work, until there is
  something to say, a quiet line says what isn't touched; a real note takes its place.
- **Removed.** The swirl dies down to 10% and the frame greys over half a second (in the light look it fades
  to the bar's empty track, never darker than the page): Portal isn't here any more.
- **Didn't open.** The swirl burns low and the sparks stop, but the frame keeps its colour: the install is fine.
- **Open Portal.** The eye opens into light out to the inside of the frame, which stays round it, and the
  buttons give way to a pulsing *Opening Portal* line. The window closes the moment the program says Portal is
  up: the installer hands over and goes. If Portal gets stuck or closes while starting, the opening closes
  again, gently, and the portal burns down to embers for **Portal didn't open**.
- **Removing.** The blocks go dark in reverse, and the swirl ends as embers.
- **Light look.** The portal is obsidian in both looks, like the launcher's covers. On a light window it loses
  its dark-only halo, stands on a soft violet ground (a radial wash of its own violet `#9550dc`, 20% at the
  centre to nothing, whatever the accent), and its sparks turn a deeper magenta so they still read.
- **Accent.** The portal is the logo, so it stays violet whatever accent is set. The accent colours the
  controls.

It draws at twelve frames a second, like a sprite sheet, and sleeps between them: at 800 × 520 with 4 px art
pixels that is about 26 000 fragments a frame. A low-power WebGL context is asked for; when there is none, or it
is lost, or it fails to compile, the still picture that was there from the first paint simply stays, and
progress is told by the bar and the words alone.

## Type

Bundled, subset WOFF2, nothing from the network: about 44 KB together, the same files the site serves.

| Role | Face | Size / line | Use |
|---|---|---|---|
| Hero | Anton, uppercase | 84 / 0.92 | STEP THROUGH. READY. UP TO DATE. |
| Display | Anton, uppercase | 44 / 0.96 | Screens with choices, errors, the uninstall question |
| Figure | Anton | 84 / 0.9 | The percentage while working |
| Eyebrow | JetBrains Mono Medium, uppercase, +0.1em | 11.5 / 1 | What and which version, above every heading |
| Lead | Inter 400 | 16 / 1.5 | The one sentence under a heading |
| Body | Inter 400 | 14.5 / 1.45 | Rows, notes, details |
| Label | Inter 600 | 14.5 | Row names, buttons (15) |
| Small | Inter 400 | 13 / 1.4 | Dates, sizes, the line under a row |

Numbers use tabular figures, so a counting number never shakes.

## Colour

The launcher's tokens (`launcher/qml/Portal/Theme.qml`), unchanged, in both looks.

| Token | Dark | Light |
|---|---|---|
| window | `#0b0911` | `#f3f0f8` |
| surface | `#13101b` | `#ffffff` |
| raised | `#1b1726` | `#f8f6fc` |
| hover | `#241e33` | `#ddd4ec` |
| text | `#f4f0fb` | `#17111f` |
| muted | `#b1a6ca` | `#55486d` |
| dim | `#8d81ab` | `#675b7d` |
| line | violet at 9% | deep violet at 10% |
| positive | `#2fe07a` | `#0d7a3c` |
| warning | `#ffb84d` | `#9a5a00` |
| danger | `#ff5d7c` | `#c11f43` |

- **Accent.** The host passes the accent; violet `#b46cff` when it has none. Filled buttons use it with ink
  worked out from its lightness, so any accent stays readable. In the light look filled buttons take the
  accent darkened just until white reads on it at 4.5:1, at most by a quarter; an accent that would turn brown
  doing so (orange, yellow) stays as it is with dark ink, so the main action is the strongest thing in the column; accent
  text is the accent darkened until it reads on white.
- **High contrast.** With a Windows contrast theme the page hands every colour to the system
  (`forced-colors`): buttons get a border, the bar and switches use Highlight, the portal stands still at
  full strength, beside the words and never behind them, so it never fights the theme's colours.

## Motion

The launcher's motion language, with the same numbers, so the two feel like one thing.

- **Arriving.** The old screen leaves with a 70 ms fade; once it is gone, the new column fades up from nothing and
  rises 8 px over 220 ms, on the emphasized curve `cubic-bezier(.2, 0, 0, 1)`, so the two never show at once
  as a ghost.
- **Hover** is a step of tone over 120 ms. Nothing grows, lifts or glows.
- **Press**: a control shrinks to 0.97 over 70 ms and acts on release.
- **Focus** rings appear at once, never animated.
- **Progress** follows the real value over 180 ms on the standard curve, and never goes back.
- **Hold to remove** fills over 1.2 s while held, and drains over 200 ms if let go.
- **Reduced motion** (from Windows, or from the host) turns all of that into cuts. The portal stands still on
  its first frame; its blocks still light with progress, because that is information, and change in steps.

Only `transform` and `opacity` animate, so everything runs on the compositor at 60 fps on an integrated GPU.

## Sound

One sound, once: a soft low glass tone when the work is done (`sound/done.mp3`, about 1.3 s, under 20 KB).
It plays only on done, only if the window is in front, at 35% volume, and not at all when the host says
Windows sounds are off or muted (`system.sounds: false`). No sound on removing: nobody needs a fanfare for that.

## Words

- Plain and short. Sentence case. No "please", no "successfully", no exclamation marks.
- Say what is happening in the words a person would use: *Downloading*, *Checking the files*, *Putting
  everything in place*. Never a phase name, never an error code on its own.
- Every number means something: *3 files changed, 412 already up to date*.
- A support code is never the message. It waits behind **Details**, small, for whoever asks for it.
- Set like print: curly apostrophes (*didn’t*), a real ellipsis (…), a no-break space between a number and its
  unit (*6.4 MB* never splits), and leads that run the full measure rather than being balanced short.
- A folder always shows its end, the part that names it, on one line in mono, with a leading … for the rest.
- Reassure with facts: *Nothing on this PC has changed*, *Your worlds and instances stay*.
- No keyboard-shortcut hints anywhere.

## Screens

| Screen | Heading | What it does |
|---|---|---|
| Welcome | STEP THROUGH. | One sentence, the size, a line on what a Portal account keeps (play statistics, with **What’s sent**), **Install Portal** and **Options**. |
| Options | OPTIONS | Version (with Change), folder with free space, Update automatically (on), shortcuts, Play statistics (on, with **What’s sent**), open Portal when done. |
| Choose a version | CHOOSE A VERSION | The newest marked, older ones with dates and notes, a pre-release switch, and a warning when the choice is older than what is installed or than the newest. |
| Working | the percentage | Real progress: phase in plain words, bytes, speed, time left, and what was skipped. The portal's frame fills with it. |
| Done | READY. / UPDATED. / REPAIRED. / ALL GOOD. / REMOVED. | What happened and how fast, in one sentence, and **Open Portal**. One soft sound. A hand-off, not a dead end: with *Open Portal when done* it opens Portal by itself a moment later. |
| Opening | (the done or up-to-date screen) | The portal opens into light, *Opening Portal* pulses where the buttons were, and the window closes once Portal is up. |
| Portal didn't open | PORTAL DIDN'T OPEN | Calm and specific: what Portal was doing when it stopped responding, closed, or was still starting after a minute, using the program's own words ("while loading your instances"). That the install is fine. **Open in safe mode** first, then **Try again** and **Get help** in the same row as on every error, and the code behind **Details**. |
| Update | PORTAL 2.2.0 | One press. Only what changed, with the size, and what's new. |
| Up to date | UP TO DATE. | Nothing to do, said so, with **Open Portal**. |
| Modify | PORTAL 2.1.1 | Update (when there is one), change version, repair, remove. |
| Remove | REMOVE PORTAL? | **Keep Portal** is the button in front; **Hold to remove** needs a press held for over a second. |
| Errors | YOU'RE OFFLINE, NOT ENOUGH SPACE, CLOSE PORTAL, THAT DIDN'T WORK | What happened, that nothing changed, and the way on. Offline and failed checks try again on their own. Close Portal watches and carries on the moment it is closed. |

A slow line is not an error: the working screen says so, keeps the time left honest on the line under the
bytes, and says that stopping keeps what is done.

## Accessibility

- Every screen has one `h1`, and arriving moves focus to the screen's primary action, while a polite live
  region reads the heading and its sentence.
- The whole flow works from the keyboard: Tab order follows the column top to bottom, then the window
  buttons. Escape goes back where there is a back. Arrow keys move through the version list and the modify
  choices.
- The progress bar is a real `progressbar` with a value and words; a phase change is announced, a byte count
  is not.
- The page lays out in DIPs, so 100% to 200% display scaling only makes it sharper. The pixel art's cell is
  picked so it lands on whole device pixels at every scale.

## PortalUpdate.exe: the window for a launcher update

Launcher updates are applied by `PortalUpdate.exe`, a small native helper in the launcher's own files (not
this page). It shows a window only if the swap has taken more than a second. It is a notice, not a decision:
nothing to answer, and one button only while it is waiting on something else (below). Native Win32 and GDI or
Direct2D, no WebView.

**Window**

- **400 × 104 DIPs** at 100% text size, per-monitor DPI aware (v2), every size below in DIPs. With Windows'
  text scaling (Accessibility › Text size) the two lines grow by that factor, and the window grows taller by
  what they need, so nothing clips; the width stays. `WS_POPUP` with no caption,
  `WS_EX_APPWINDOW` so it is on the taskbar with Portal's icon and the title *Updating Portal*.
- Centred on the monitor Portal's window was on (from the launcher's last window rectangle, else the primary
  monitor's work area).
- Shown without taking focus (`SW_SHOWNOACTIVATE`), never topmost.
- Windows 11: round corners (`DWMWCP_ROUND`) and the system shadow. Windows 10: square, with a 1 px border,
  `#2a2238` dark and `#d9d0e8` light.
- Not closable while files are being swapped: Alt+F4 is ignored then, because stopping half way would leave
  Portal broken. While it is still *waiting* for something to close, nothing has been touched yet, so the
  window shows **Cancel** (below) and Alt+F4 does the same. It never steals the keyboard.
- **Timing.** Shown 1 s after the swap starts, if it is still going, fading in over 120 ms (layered window
  alpha 0 to 255, ease-out; at once with animations off). Once shown it stays at least 600 ms, so it never
  flickers. On success it says *Opening Portal*, and closes when Portal's window appears (see below for when it doesn't).

**Look** (dark and light from `AppsUseLightTheme`, the accent from `HKCU\Software\PortalLauncher\Accent`)

| | Dark | Light |
|---|---|---|
| Background | `#0b0911` | `#f3f0f8` |
| Title | `#f4f0fb` | `#17111f` |
| Second line | `#b1a6ca` | `#55486d` |
| Bar track | `#1e1a29` | `#e2dcea` |
| Bar fill | the accent, else `#b46cff` | the accent darkened until white reads on it at 4.5:1 (at most a quarter), else `#9056cc` |

- **High contrast** (`SPI_GETHIGHCONTRAST`): `COLOR_WINDOW` background, `COLOR_WINDOWTEXT` for both lines, a
  1 px `COLOR_WINDOWTEXT` border round the bar's track, `COLOR_HIGHLIGHT` fill.

**Layout**

```
 24                72                                                   376
 ┌──────────────────────────────────────────────────────────────────────────┐
 │  ▄▀▀▄       Updating Portal                            (Semibold 14)       │  title baseline 42
 │  █  █       Portal 2.2.1 · putting files in place      (Regular 12)        │  second line baseline 61
 │  ▀▄▄▀       ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━  4 px, radius 2  │  bar top 74
 └──────────────────────────────────────────────────────────────────────────┘
```

- **The mark**: Portal's icon, 36 × 36, left 24, so 12 px stand between it and the text at x 72; centred on
  the text block as laid out (the title's ascender top at 30 to the bar's foot at 78, so centre 54): top 36
  at 100% text size, and with every line the text grows by, half that line lower. Load the icon from the exe with
  `LoadIconWithScaleDown` at the device size, so the pixel art stays crisp. It is the portal, still.
- **Type**: Segoe UI Variable Text (Segoe UI on Windows 10). Title Semibold 14 px; the second line Regular
  12 px. Both start at x 72 and end before x 376 (x 296 while Cancel shows). The second line wraps rather
  than ellipsizing, up to three lines (translations run long); the bar moves down with it and the window
  grows by each extra line's height (17 px at 100%), so it never clips and never truncates.
- **Cancel** (only while waiting): a standard push button, 72 × 28, right edge at 376, centred on the title
  and second line, Segoe UI Variable Text 12 px, the system's button look (`BS_PUSHBUTTON` with the
  dark-mode theme in dark). It has the keyboard focus ring only if the person tabs to it.
- **The progress bar**: x 72 to 376, 4 px tall, radius 2, top 74. Files put in place over files to put in
  place; it never goes back. Without a total, a 26%-wide segment sweeps left to right every 1.1 s on
  `cubic-bezier(.3, 0, .3, 1)`; with animations off (`SPI_GETCLIENTAREAANIMATION`) there is no segment at
  all: the whole track shows in the fill colour at 30% opacity, which reads as "working" and never as a
  part done. Expose it to UI Automation as a progress bar (a `PROGRESS_CLASS` child that the window paints
  over is enough), with the second line as its name.

**Words**: this file ships with every release, so it may name the version it brings.

| When | Title | Second line |
|---|---|---|
| Swapping | Updating Portal | Portal 2.2.1 · putting files in place |
| Done | Portal updated | Opening Portal |
| Rolled back | Portal didn’t update | Nothing changed. Opening the version you had. |
| Waiting for what holds the files | Updating Portal | Waiting for Minecraft to close |
| Still waiting after 2 min | Updating Portal | Close Minecraft to finish, or cancel to update Portal later |
| Swapping for over 30 s | Updating Portal | Still putting files in place. This can take a while on a slow disk. |

*Minecraft* stands for whatever holds Portal's files: Minecraft (a `javaw.exe` Portal started), else the
program's own name from its version info (`FileDescription`), else *another program*.

The bar shows only while swapping. While waiting it is hidden (nothing is happening yet); on done it fills and
stays full. On roll back the track goes and a 24 × 4 px stub in the danger colour (`#ff5d7c` dark, `#c11f43`
light, `COLOR_WINDOWTEXT` in high contrast) stays at the bar's start, so the window reads as *didn't* at a
glance, before the words. *Unchanged* (undone, nothing to reopen) shows the same stub: it is the same outcome. While
the window says a repair is coming, there is no bar at all.

The taskbar title follows the title column (*Portal updated*, *Portal didn’t update*).

**Waiting** waits as long as it takes; nothing has been touched while it waits. At 2 minutes the second line
changes as above, and the taskbar button flashes once (`FlashWindowEx`, `FLASHW_TRAY`, count 1), because the
window never takes focus. **Cancel** (or Alt+F4) leaves the update staged and closes without opening
anything: the launcher puts it in the next time it closes, and its notifications say an update is waiting.

**Words** come from `apply-words.json`, which the launcher writes into the staging folder beside the files,
in the launcher's own language, before it hands over. UTF-8, one flat object; `{version}` and `{holder}` are
filled in by `PortalUpdate.exe`. Any key that is missing, empty or unreadable falls back to the English below,
key by key, and a file that doesn't parse means English throughout.

| Key | English |
|---|---|
| `lang` | `en` (BCP 47; a right-to-left language mirrors the layout) |
| `title.updating` | Updating Portal |
| `title.done` | Portal updated |
| `title.failed` | Portal didn’t update |
| `line.swapping` | Portal {version} · putting files in place |
| `line.slow` | Still putting files in place. This can take a while on a slow disk. |
| `line.opening` | Opening Portal |
| `line.rolledBack` | Nothing changed. Opening the version you had. |
| `line.waiting` | Waiting for {holder} to close |
| `line.waitingLong` | Close {holder} to finish, or cancel to update Portal later |
| `holder.minecraft` | Minecraft |
| `holder.other` | another program |
| `button.cancel` | Cancel |

**Opening Portal.** It watches Portal start the way the installer does (up to 60 s). If Portal's window
appears, it closes. If Portal stops responding, closes while starting, or is still starting after 60 s, it
starts `PortalLauncherInstaller.exe --not-opened <state> [--code <code>] [--doing "<what Portal was doing>"]`,
`<state>` one of `stuck`, `crashed`, `starting`, and closes. The installer opens straight on its **Portal didn't
open** screen with safe mode first, exactly as after its own *Open Portal*, so the hand-off never ends in
silence.

After *Rolled back*, it opens the old Portal and closes 3 s later; the launcher says what happened in its
notifications. No sound.

## What the program does for the page

See `README.md` beside this file: the list the host team builds against.
