# The lab: seeing the launcher without building it

This is how the new window is worked on and checked, by people and by agents, on a PC
that has no compiler. Three things make it up:

1. **A lab build.** GitHub builds the branch with the scripted UI driver in
   (`-D Launcher_UI_DRIVER=ON`). It is the real launcher plus a way to drive its
   window from a script while nothing shows on the screen.
2. **The interface loaded from disk.** With `PORTAL_QML_DIR` set, the launcher
   reads `launcher/qml/Portal` from the source tree instead of the copy packed into
   the exe. Change a `.qml` file, run again, and the change is there: seconds, not a
   30 minute build.
3. **Scripts.** A JSON list of steps (open this page, click that, take a picture)
   and a throwaway data folder, so a run never touches anybody's real launcher.

Players get none of this. A release has the interface packed inside the exe and no
driver. Nothing is downloaded at run time.

## From nothing to a picture

```powershell
# once per PC, and again whenever C++ changed: about 15 minutes, plus any wait for a free machine
tools\dev\lab-build.ps1

# once: a throwaway data folder with twelve made-up instances and a made-up account
tools\dev\make-fixture.ps1 -Out C:\temp\fixture -Count 12

# every time: run a script against the files in this tree
tools\dev\run-ui-script.ps1 -Fixture C:\temp\fixture -Script walk.json -Out C:\temp\shots -FromSource
```

`walk.json`:

```json
[
  {"do": "resize", "w": 1400, "h": 900},
  {"do": "wait", "ms": 2500},
  {"do": "call", "cmd": "go", "page": "settings", "args": {"section": "portal"}},
  {"do": "wait", "ms": 1500},
  {"do": "shot", "name": "settings-portal"}
]
```

The run prints the start-up time, every QML warning and every step that failed,
and leaves `settings-portal.png` and `results.json` in `-Out`. **Look at the
pictures.** A run with no warnings can still be a screen that looks wrong.

## Pictures that look like somebody's Portal

The first run on a fixture turns its made-up packs into real ones (`real-library.mjs`): real Modrinth packs with
their own names, icons, pictures, versions and mods, screenshots, world icons, and a signed-in player with a skin
of their own. The player is WrenHollow, who does not exist. Nothing needs asking for; it takes about half a
minute, once per fixture.

- For a fuller library: `node tools\dev\real-library.mjs <fixture> --add 8` before the first run.
- For a life with worlds, hours and a history: start from `stats-fixture.ps1` instead of `make-fixture.ps1`.
- `-Plain` on `run-ui-script.ps1` keeps the made-up names. The checks use it, so they measure the same thing
  every time and need no connection.
- The packs belong to their makers. Their names and pictures are fetched when needed and kept in the temp folder
  for a week. **Never commit them**, and never put a picture that shows them on the website or in a release.
- A picture waits by itself until the page is all there, so a script needs no guessed `wait` before a `shot`.
- For friends online: `friends-fixture.ps1 -Fixture <fixture>` after the first run, and as the script's first step
  `{"do": "call", "cmd": "friends", "what": "replay", "dir": "<fixture>/friends-replies", "dataset": "real"}`.

## What a change needs

| You changed | What to do |
| --- | --- |
| a `.qml` or `.js` file under `launcher/qml/Portal` | run again with `-FromSource` |
| a new `.qml` file | the same: the index is rewritten before each run |
| C++ (anything the QML reads from a backend, a new property or signal) | push, `lab-build.ps1` again |
| a `.frag` shader | compile it to `.qsb` (`launcher/qml/Portal/shaders/build.cmd`, needs Qt), or a new lab build |

QML that reads a C++ property the lab build does not have yet sees `undefined`. The
page still loads; the new part just does not show until the lab build is new too.

GitHub does **not** check QML: the files are packed as they are. A typo in a `.qml`
file passes the build and the tests and shows up as the classic window on
somebody's PC. A scripted run with `-FromSource` is the check. Run one before
pushing anything that touches the interface.

## The pieces

| File | What it does |
| --- | --- |
| `tools/dev/lab-build.ps1` | starts the lab build on GitHub, waits, unpacks it to `_gate\lab\app` (or `-To`) |
| `tools/dev/write-qmldir.ps1` | writes `launcher/qml/Portal/qmldir`, the index `import Portal` needs from disk; ignored by git |
| `tools/dev/make-fixture.ps1` | the throwaway data folder; `-Count`, `-Content`, `-Stress`, `-FirstRun` |
| `tools/dev/real-library.mjs` | turns a fixture's made-up packs into real ones; run by itself the first time a fixture is used |
| `tools/dev/run-ui-script.ps1` | one scripted run; `-FromSource`, `-Exe`, `-Plain`, `-LiveSites`, `-Account`. Ends with exit code 1 and a `BROKEN BINDINGS` list when a screen reads a name that is not there ("Unable to assign", `ReferenceError`, `TypeError`…): fix those before pushing, they are features silently missing. `-Lenient` only lists them |
| `tools/dev/check.ps1 -NoBuild -NoTests -FromSource` | a walk of every page that fails on a warning, a slow frame or a page that keeps drawing |
| `tools/dev/page-load-check.ps1` | breaks a page in a copy of the interface and checks that the window says so, and that "Try again" brings the page once the file is right |
| `tools/dev/*-fixture.ps1` | dress a fixture for one area (friends, wardrobe, onboarding, skin history) |
| `launcher/ui/shell/UiDriver.cpp` | the driver itself: every step is an `if (what == "...")` there |
| `launcher/qml/Portal/shell/Main.qml`, `function lab(c)` | the commands a `call` step can give the window |

`run-ui-script.ps1` runs this tree's own `build\Release` if there is one, else the
lab build in `_gate\lab\app`, else the exe `PORTAL_LAB_EXE` names. One lab build
can serve several worktrees: set `PORTAL_LAB_EXE` and point each tree's
`-FromSource` at its own files.

Without the scripts it is three environment variables:

```
PORTAL_QML_DIR     the folder that contains "Portal" (needs Portal\qmldir, see write-qmldir.ps1)
PORTAL_UI_SCRIPT   the JSON file of steps
PORTAL_UI_OUT      where pictures and results.json go
PORTAL_UI_TIMEOUT  seconds before a stuck run is ended (exit code 2)
PORTAL_UI_ORIGINS  1: a "wakes" step also says where a timer nobody listens to was made
portallauncher.exe -d <fixture>
```

`PORTAL_QML_DIR` works in every build, the installed one too, which is handy for
looking at a change by hand. The script variables only do something in a lab build.

## Steps

Every step is an object with `do`. A target is `object` (an `objectName` in the
QML, anywhere in the window) or `x` and `y`; `fx` and `fy` pick a point inside the
object (0 to 1, default the middle).

| `do` | Fields | |
| --- | --- | --- |
| `resize` | `w`, `h` | size of the window; pictures come out at the screen's scale |
| `wait` | `ms` | |
| `shot` | `name`, `now`, `ms` | `<name>.png` in the out folder. On a real-looking library it first waits until nothing on screen is loading and the picture stands still (at most `ms`, 20 s), and notes `unsettled` in the results if something still was; `now` takes it at once, for a picture of the loading itself |
| `call` | `cmd` and whatever it takes | a lab command, see below; the answer lands in `results.json` |
| `until` | `call`, `key`, `ms` | repeats a lab command until its answer has `key` true |
| `click`, `doubleclick`, `rightclick`, `move`, `press`, `release` | a target | a `click` with `"button": "back"` or `"forward"` is one of the two at the side of a mouse |
| `drag` | a target, and where to | |
| `wheel` | a target, `dy` (-120 is one notch down), `repeat`, `every` | |
| `key` | `keys` | a shortcut as Qt writes it: `Esc`, `Ctrl+K`, `Return` |
| `type` | `text` | into whatever has focus |
| `animate` | `object`, `property` (default `contentY`), `to`, `ms` | moves a property; the way to scroll a page to a place |
| `idle`, `frames`, `wakes`, `stats`, `trace*`, `spin`, `tap` | | measuring: frames drawn at rest, frame pacing, memory, what woke the process |
| `close`, `window`, `game` | | closing as a person does, minimizing, pretending a game runs |

Things that go wrong:

- **`target not found`**: no item has that `objectName`, or it is not made yet
  (a dialog that is closed, a row that is off the list). Open it first.
- **A click that lands outside the window**: the item is below the fold. Scroll it
  in with `animate` on the page's scroll area (`settingsScroll` on settings pages)
  and then click.
- **Exit code 3 and `"shell": "classic"`**: the interface did not load. With
  `-FromSource` that is a QML error or a missing index; the reason is in
  `stderr.txt`.
- **"This page did not open"**: the page's QML has an error; `stderr.txt` names the file and line. Portal reads the
  file again on "Try again", so it can be put right while the window is open.
- **`Cannot install element ... into protected module`**: a run by hand with `PORTAL_QML_DIR`, an older lab build and
  little free memory. Set `QML_DISK_CACHE=aot`, as `run-ui-script.ps1 -FromSource` does. `Window::load` says why.
- **Exit code 2**: the run did not end in time, most often a native dialog nobody
  can answer.

## One window for many runs

Starting the launcher is the slow part of a run. With `PORTAL_UI_FOLLOW` naming a folder, a lab build does not end after
its script: it writes `results.json` and waits for a file `next.json` in that folder, `{"out": "<folder>", "steps": [...]}`.
Write it under another name and rename it, so it is never read half done; the launcher removes it when it takes it.
Two steps are for this: `reload` reads the interface again from its files (`dir` for another tree's `launcher/qml`, with
its `qmldir` written; `lang` for another language), and `quit` ends the run. Give such a run a long `PORTAL_UI_TIMEOUT`.

## Lab commands (`call`)

The whole list is `function lab(c)` in `Main.qml`. The ones used most:

| `cmd` | Fields | |
| --- | --- | --- |
| `go` | `page`, `args` | `home`, `library`, `discover`, `wardrobe`, `friends`; `settings` with `{"section": "general"}` (`appearance`, `minecraft`, `performance`, `mods`, `folders`, `network`, `accounts`, `portal`, `sync`, `storage`, `privacy`, `shortcuts`, `about`); `instance` with `{"id": "...", "tab": "overview"}` (`content`, `worlds`, `servers`, `screenshots`, `logs`, `settings`) |
| `back` | | |
| `theme` | `dark` (true or false), `accent` | light or dark, and optionally the accent colour |
| `friends`, `dataset` | | the friends page from written-down Modrinth replies (`friends-fixture.ps1`) |
| `newInstance`, `export`, `duplicate`, `remove` | `id` | open that dialog |
| `toast` | | show a toast |
| `launchState`, `running`, `instanceState` | | what the launch button and cards show, without a game |
| `prop`, `probe`, `invoke`, `where`, `layout`, `focusOrder` | | read a property, find an item, call a function, see where things are |

## What a lab build fakes

So that a run is safe and repeatable, a lab build started with a script:

- never starts the game, never opens a browser, never shows a window or a dialog;
- answers Modrinth's account and friends calls from written-down replies
  (Discover and, with `-LiveSites`, update checks ask the real sites);
- stands in for Microsoft sign-in and for Discord.

## Signed in to a Portal account

The Portal account service is real code in a lab build, talking to whatever
`PORTAL_API_URL` names. The fixture's Minecraft account is made up and cannot
prove anything to a service, so the service's own repository brings a stand-in:

```powershell
# in portal-api, left running: a local service, a made-up player, and friends in every state
# (playing with an open world, playing and asking first, away, online, offline, a request each way)
$env:WRANGLER = '<path to>\wrangler.js'; $env:PORT = '8795'
node test\lab.mjs C:\temp\lab

# in the launcher tree: the run is signed in as that player
tools\dev\run-ui-script.ps1 -Fixture C:\temp\fixture -Script walk.json -Out C:\temp\shots -FromSource -Account C:\temp\lab\lab-account.txt
```

While a run is up, lines appended to `C:\temp\lab\lab-cmd.txt` make the friends
act: `play juniper ask`, `knock moss_cat`, `invite juniper`, `request nethernaut`,
`answer juniper yes`, `idle redstone_ray`, `stop juniper`. With a `wait` step in
the script that is how a knock, an invite or a friend coming online is seen.

A lab build takes that sign-in (`PORTAL_LAB_ACCOUNT`) only in a scripted run and
only for a service on this PC. No other build knows the variable. Hosting or
joining a real world still needs two real accounts and a game; that is tried by
hand with installed builds.

## The classic window

`run-ui-script.ps1 -Classic` starts the classic window, kept off the screen like every widget window. It has no page of
the new interface: `Portal::Window::openPage` ends in `ui/classic/ClassicPages`, which opens dialogs, settings pages and
instance windows of its own. So the usual steps have nothing to press, and besides `wait` there are these:

- `{ "do": "action", "text": "Shared Worlds..." }` triggers a menu entry, by its words or its object name.
- `{ "do": "grab", "class": "MainWindow", "name": "classic", "w": 1200, "h": 760 }` saves a picture of a widget window.
  `NoticeList` is the list under Notifications, `StatsDialog`, `MessagesDialog`, `ProfileDialog` and
  `SharedWorldsDialog` are what they are called.

## Rules

- A lab build is **never** released or installed for somebody: it carries the
  driver, the stand-ins and private Qt parts. Releases come from the ordinary build.
- Run only against a folder `make-fixture.ps1` made. Never point a run at the real
  data folder, and never copy a real `accounts.json` into a fixture: a second
  launcher using the same Microsoft sign-in can sign the person out of the first.
- `run-ui-script.ps1` gives each run its own `LOCALAPPDATA`, `<Out>\localappdata`, made fresh. A
  launcher keeps how its last start went in `%LOCALAPPDATA%\PortalLauncher\startup.txt`. A run killed at its
  timeout would leave a failed start in the person's own file, and their Portal would then ask about safe mode.
  Start a lab launcher any other way only with `LOCALAPPDATA` pointed at a scratch folder too.
- **No run waits for a person.** A start that takes over 25 seconds (a busy PC) makes the launcher ask whether to
  keep waiting. In a scripted run a lab build answers its startup questions itself and writes them to `stderr.txt`;
  for lab builds made before 2026-12-22, `run-ui-script.ps1` answers for its own launcher and says so in its output.
  A lab launcher started without the runner and without `PORTAL_UI_SCRIPT` still asks, so start it through the runner.
- A lab build is as old as the commit it was made from (`lab.txt` beside the exe
  says which). After C++ changes, make a new one before believing a picture.
- Keep run output out of the repository: `_gate\` is ignored, anything else is not.
