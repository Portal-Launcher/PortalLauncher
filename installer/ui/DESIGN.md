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
- **The apply window** is **400 × 112**, a separate size the host uses only for `--apply`, and only when the
  swap takes more than a second. It has no title bar and no buttons: it is a notice, not a decision.

## Composition

The site's hero, turned into a window: words on the left, the portal on the right.

- **The column** is 420 px wide, 48 px from the left edge. Every screen is three parts in it: a head (a small
  mono line, a heading, one sentence), a body that takes the room left, and the actions.
- **The actions sit in the same place on every screen**, the bottom of the column, primary first. Your hand
  learns where the next step is, and it is always there: Install, Update, Open Portal, Try again, Keep Portal.
- **Big moments are bottom-heavy.** Welcome, done and up to date set their heading low and large, right above
  the button, like the site. Screens with choices set it at the top and smaller, and give the body the room.
- **Nothing jumps while it works.** The working screen keeps one note's room above the buttons. A slow line,
  a file fetched again, or the question "Stop now?" takes that room, so the figure and bar never move.
- **Lists that scroll fade** at the edge where more is waiting, and the chosen version is always in sight.
- **The portal stays put.** It sits in the middle of the space to the right of the column, and it never moves
  between screens. Only the column changes. What changes on the portal is its state (below).
- **Sparks** drift across the whole window and are pulled into the portal, and they keep out of the column,
  so nothing ever crosses the words.

## The portal

The launcher's portal (`launcher/qml/Portal/shaders/vortex.frag`) as the website draws it
(`portal-web/src/js/vortex.glsl`): one fragment per art pixel, scaled up with crisp edges. Its frame is twelve
blocks, the way the website's year story draws it, and that is what makes it more than decoration here:

- **Idle.** Every block lit, the vortex turning, sparks falling in. The same picture as the site.
- **Working.** On **Install** the frame drains dark in a quarter second and the swirl dims. Then the blocks light
  one by one, clockwise from the top, as the work goes: the frame *is* the progress, and the bar beside it says
  the same thing in numbers. The swirl gathers strength with it.
- **Done.** The last block lands, the whole frame flashes once from the top round, and the vortex burns at full
  strength with a white eye.
- **Open Portal.** The opening eats outward from the eye, as in the launcher's own setup, and the window hands
  over to Portal as it does.
- **Removing.** The blocks go dark in reverse, and the swirl ends as embers.
- **Light look.** The portal is obsidian in both looks, like the launcher's covers. On a light window it loses
  its dark-only halo and its sparks turn a deeper magenta so they still read.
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
| warning | `#ffb84d` | `#8a5300` |
| danger | `#ff5d7c` | `#c11f43` |

- **Accent.** The host passes the accent; violet `#b46cff` when it has none. Filled buttons use it with ink
  worked out from its lightness, so any accent stays readable. Accent text in the light look is the accent
  darkened until it reads on white.
- **High contrast.** With a Windows contrast theme the page hands every colour to the system
  (`forced-colors`): buttons get a border, the bar and switches use Highlight, the portal stands still at
  full strength, beside the words and never behind them, so it never fights the theme's colours.

## Motion

The launcher's motion language, with the same numbers, so the two feel like one thing.

- **Arriving.** A new screen's column fades up from 30% and rises 6 px over 180 ms, on the emphasized curve
  `cubic-bezier(.2, 0, 0, 1)`. The old one leaves with a 70 ms fade at the same time. Nothing waits for it.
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
- Reassure with facts: *Nothing on this PC has changed*, *Your worlds and instances stay*.
- No keyboard-shortcut hints anywhere.

## Screens

| Screen | Heading | What it does |
|---|---|---|
| Welcome | STEP THROUGH. | One sentence, the size, **Install Portal** and **Options**. |
| Options | OPTIONS | Version (with Change), folder with free space, Update automatically (on), shortcuts, open Portal when done. |
| Choose a version | CHOOSE A VERSION | The newest marked, older ones with dates and notes, a pre-release switch, and a warning when the choice is older than what is installed or than the newest. |
| Working | the percentage | Real progress: phase in plain words, bytes, speed, time left, and what was skipped. The portal's frame fills with it. |
| Done | READY. / UPDATED. / REPAIRED. / ALL GOOD. / REMOVED. | What happened, in one sentence, and **Open Portal**. One soft sound. |
| Update | PORTAL 2.2.0 | One press. Only what changed, with the size, and what's new. |
| Up to date | UP TO DATE. | Nothing to do, said so, with **Open Portal**. |
| Modify | PORTAL 2.1.1 | Update (when there is one), change version, repair, remove. |
| Remove | REMOVE PORTAL? | **Keep Portal** is the button in front; **Hold to remove** needs a press held for over a second. |
| Errors | YOU'RE OFFLINE, NOT ENOUGH SPACE, CLOSE PORTAL, THAT DIDN'T WORK | What happened, that nothing changed, and the way on. Offline and failed checks try again on their own. Close Portal watches and carries on the moment it is closed. |
| Apply | Updating Portal | The tiny window: the portal mark, one line, a bar. |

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

## What the program does for the page

See `README.md` beside this file: the list the host team builds against.
