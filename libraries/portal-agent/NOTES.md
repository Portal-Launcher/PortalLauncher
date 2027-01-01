<!-- SPDX-License-Identifier: GPL-3.0-only -->
# Portal Launcher agent

The in-JVM half of two launcher features: the launch timeline and Instant Play. One jar, attached with
`-javaagent:` to any Minecraft: Java Edition client (vanilla, Fabric, Quilt, Forge, NeoForge), Java 8 to 25.
The rule it is built around: if anything in it fails, the game starts as if the agent was not there.

Research background: `notes/runtime-research.md` sections 2.3, 3.3 item 5 and 3.6 idea A.

This copy lives in `libraries/portal-agent` of the launcher. The launcher's CMake builds `portal-agent.jar` into its
`jars` folder (the `Shade` tool relocates ASM at build time, a Java program, no platform specific step) and installs
it next to the other jars. `test.cmd` is the Windows test runner described below.

## Multiplayer players

The launcher adds `players=on` to its agent options. Player detection is independent of the runtime tuning switch.
Every five seconds, on the render thread, it reads the connection's player list through named Mojang, Yarn/intermediary,
or legacy MCP getters. It reports other players as `PORTAL_PLAYER <uuid> <name>`, once when their name changes
and at most once a minute otherwise. The launcher's friends backend keeps the last 100 UUIDs and links a player
only after the user chooses the matching friend. A name change updates an existing link by UUID.

Detection skips clients whose class or method mappings are unavailable, including older obfuscated vanilla clients.
It also skips a session when the local UUID is unavailable, rather than recording the local player as a stranger.
It never opens a connection to the server or changes the world. An unsupported getter or reflection failure leaves
Minecraft running normally. Profile lookup and skin images are handled by the launcher.

## Build and test

```
build.cmd
```

Compiles with plain `javac --release 8` and `jar`, relocates ASM into the jar, builds the fake game and runs
every test headlessly (no window, no Minecraft, no network). The last line is `TESTS OK`. Output goes to
`build\`, which is generated. `PORTAL_BUILD_JDK` overrides the compiler JDK (default
`%APPDATA%\PrismLauncher\java\java-runtime-gamma`, a 17, any JDK 17 or newer works). The test matrix runs on
every runtime under `%APPDATA%\PrismLauncher\java\` (`PORTAL_TEST_JDKS`, homes separated by semicolons,
replaces the scan). Result: `build\portal-agent.jar`, about 154 KB.

### Bytecode library

| | |
|---|---|
| Library | ASM 9.10.1, newest 9.x on Maven Central (2026-05). Its `Opcodes` go up to `V27`, so it reads Java 25 class files |
| License | BSD 3-Clause, text in `lib/ASM-LICENSE.txt`, copied into the jar as `META-INF/ASM-LICENSE.txt` |
| `lib/asm-9.10.1.jar` | SHA-1 `ada2141c0cc52ee8f5c48cd5fa4ce0e794f22236`, checked against Maven's `.sha1` at download and again by every build |
| `lib/asm-commons-9.10.1.jar` | SHA-1 `4229e4c55fd8e01c23f9fe9884075cc628aacc50`. Build step only, not shipped: `ClassRemapper` lives in asm-commons, not in the core jar |
| Relocation | `org.objectweb.asm` becomes `io.github.portal_launcher.agent.shaded.asm` (38 classes). The `Shade` build tool (`src/main/java/.../build/Shade.java`) runs `ClassRemapper` over ASM and over the agent's own classes, also rewrites the literal `"org/objectweb/asm/"` strings ASM tests its own class names against, and fails the build if any class still names the old package |

The only network use was the one-time download of the two jars.

## Design

```
premain
  Options.parse                      never fails, bad values become warnings and safe defaults
  neither gate nor timeline?  stop   nothing is touched, no transformer
  Timeline.start                     reads the JVM start time on its own thread (ManagementFactory is slow)
  BridgeInstaller.install            bridge jar to the bootstrap class path, checked from the bootstrap loader
  Bridge.install(hooks)              two Runnables: window hook (gate, window-create), frame hook (first-frame)
  addTransformer(Transformer)        not retransform-capable
  Gate.start                         background connect to the launcher
```

| File | Job |
|---|---|
| `PortalAgent` | `premain`, wires the rest, catches everything |
| `Options` | agent argument parsing |
| `Timeline`, `Console` | marker lines, warnings. `Console` keeps the original stdout and stderr, because Minecraft swaps `System.out` for a logger |
| `Transformer` | class name watching for the timeline, and the one rewrite |
| `BridgeInstaller`, `bridge/Bridge` | the bootstrap bridge |
| `Gate` | the release channel |
| `build/Shade` | build step, not in the jar |

### Never break a launch

- `premain` is one try/catch. No transformer is registered unless the bridge is in place and verified.
- The transformer returns `null` at once for every class it has no business with (a first-character check, two
  string compares for `o...` names, then `null`). Any exception while rewriting hands back the original bytes
  and prints one warning line on stderr. Warnings are capped at 20 lines.
- The hook that is injected cannot throw: see "What is injected" below.
- If the bridge cannot be reached from a class's loader, the hook does nothing and the game continues
  ungated (no `gate-waiting` line then, the launcher must not wait for one forever).
- A second copy of the agent in the same JVM sees the bridge already there, warns once and stays inactive.
- Gate failure policy: the launcher refuses the connection means it is gone, the game exits (92). Any other
  connect failure (blocked, unreachable) is a problem of the machine, the gate is disabled with a warning and
  the game goes on.

### The bridge

Injected bytecode must call something every class loader can resolve, including loaders that cannot see the
agent (Knot, ModLauncher, LaunchWrapper, a `URLClassLoader` with a null parent). So the only thing injected
code names is `io.github.portal_launcher.agent.bridge.Bridge`, one tiny class that uses java.base types only.
The build packs it into `portal-bridge.jar`, embedded in the agent jar (and kept out of the agent jar's own
class list, so the agent never sees a second copy). At startup the jar is written once to
`<bridgeDir or java.io.tmpdir>/portal-bridge-<crc32><length>.jar` (content compared, written to a temp name and
renamed so two JVMs starting together never read half a file), then
`Instrumentation.appendToBootstrapClassLoaderSearch` adds it, and `Class.forName(..., null)` proves the bootstrap
loader finds it. `Bridge` keeps two `Runnable` hooks that the agent sets, so it never names an agent class.

Proof: every scenario with `fake.parent=null` loads the fake `org.lwjgl.glfw.GLFW` through a `URLClassLoader`
whose parent is null, and the gate holds and releases it. A second loader refuses to delegate the bridge's
name at all (`fake.parent=blocking`): the hooks then do nothing, the game finishes normally, nothing reaches
the game's stderr.

Named modules. An explicit named module cannot call a class of the bootstrap unnamed module without a read
edge. Checked here with a small program: on 17, 21 and 25 a module class calling a class added with
`-Xbootclasspath/a` or `appendToBootstrapClassLoaderSearch` fails with `IllegalAccessError`, even after
`ModuleLayer.Controller.addReads` for another module. The JDK repairs this itself for the case that matters:
when an agent changes a class of a named module, the module gets default read edges to the boot and app unnamed
modules. Tests `named module` and `named module with hand-wired reads` (a fake GLFW as a real module in its own
layer) pass on 17, 21 and 25 with the agent doing nothing special. An earlier build of the agent also granted the
edge itself with `Instrumentation.redefineModule`; removing that changed no result, so the code is gone. On Java 9
to 16 this was not run (no such runtime in the launcher's folder). If the edge were ever missing, the hook's
guard swallows the error and the gate does not engage, the game still runs.

### What is injected

Only two classes are ever rewritten, and only when they are defined: `org.lwjgl.glfw.GLFW` and
`org.lwjgl.opengl.Display`. In each, the first instruction of the matching methods becomes one call:

| Class | Methods (all overloads) | Hook |
|---|---|---|
| `GLFW` | `glfwCreateWindow` | window hook |
| `GLFW` | `glfwSwapBuffers` (timeline only) | frame hook |
| `Display` (LWJGL 2) | `create` | window hook |
| `Display` | `update(boolean)` only (timeline and frame meter) | frame hook |
| `GLFW` | `glfwPollEvents` (worlds on only) | poll hook, drives the world |
| `Display` | `update(boolean)` (worlds on only), after the frame hook | poll hook |
| `SDLVideo` (26.3 on) | `SDL_CreateWindow`, `SDL_GL_SwapWindow` | window hook, frame hook |
| `SDLEvents` (26.3 on) | `SDL_PollEvent` (worlds on only) | poll hook |
| the game's listener | the `(InetAddress, int)` method, which moves to `portal$listen0`; ours takes its place (worlds on only) | address to 127.0.0.1, then the door |
| the game's `LanServerPinger` | `run()` start (worlds on only) | the agent stops Portal's own announcer |
| the world (`MinecraftServer` subclass) | every constructor, right after it called `MinecraftServer`'s (worlds on only) | the world is known |

#### Mojang's shrunken files

Nothing we add may read a variable of the game's methods later than where the game itself still needs it. Up to
1.21.11 the game went through ProGuard, whose stack map frames leave out every variable a method is done with,
`this` among them. A hook before the `return` that loads `this` is then refused by the JVM (`VerifyError`), and with
it the whole class: up to Portal 2.3.0 no singleplayer world of an unmodded game opened, 1.12.2 went back to the
menu and 1.21.11 stayed at "Loading terrain". What javac writes has no such frames, so a stand-in class never shows
it. `tools/every_game.py` gives what the agent changes in every release from 1.7.10 on to the verifier, and
`tools/platform/own_world.py` plays the real games (workflow "Own worlds").

`Display.update()` calls `update(true)`, so only the overload that does the work is hooked. Hooking both would count
every LWJGL 2 frame twice in the frame meter.

The call is `invokestatic <same class>.portal$windowCreate()V` (or `portal$frame()V`), and those two methods are
added to the class as private static synthetic methods whose whole body is
`try { Bridge.windowCreate(); } catch (Throwable t) { }`. Consequences:

- Additive: nothing is removed or reordered, a method only gains one call that changes neither locals nor stack.
  `max_stack` and `max_locals` stay as they are.
- Stack map frames: the only new frame is the handler of the hook method, written by hand (and omitted for
  class files older than version 50, which have none). The fake `glfwSwapBuffers` starts with a loop, so its
  first instruction is a branch target with a frame at offset 0, and the call sits before that label, not in
  the loop. Classes are verified by the JVM in the tests: rewritten copies of the fake classes at class file
  versions 49, 50, 51 and 52 are loaded and run on every runtime.
- Idempotent: a class that already has a `portal$` method is left alone (another copy of the agent, or a
  redefinition). Checked by running the transformer on its own output.
- Other agents and Mixin: the agent sees the bytes after Mixin (it runs at define time, below the loader). It
  changes nothing else, uses `canRetransform=false`, and the tests run it before and after another agent and
  with a Mixin-style rewrite of the same method done earlier by the fake mod loader, all still working.
- Classes passed through ASM are copied, not recomputed: no `COMPUTE_FRAMES`, so no class is ever loaded
  during the transform.
- A hooked method costs one static call and, after the first call, one plain `boolean` read in `Bridge`.

### Timeline

Lines are `[portal] <event> <millis since JVM start>` on stdout, from `ManagementFactory.getRuntimeMXBean()
.getStartTime()`. Each event is printed once.

| Event | When |
|---|---|
| `jvm-start` | `premain`. The value is the time premain began (the start time is read on a helper thread, so no premain time is lost, and every other line waits for it so the order never changes) |
| `main-class` | first load of `net.minecraft.client.main.Main`, `net.fabricmc.loader.impl.launch.knot.KnotClient`, `cpw.mods.bootstraplauncher.BootstrapLauncher`, `org.quiltmc.loader.impl.launch.knot.KnotClient` or `net.minecraft.launchwrapper.Launch` |
| `loader-ready` | first class named `net.minecraft.client.*` defined by a class loader other than the system one, or by the system one when no loader main (the four above, not vanilla's) was seen, which is vanilla |
| `window-create` | `glfwCreateWindow` (or `Display.create`) is let through. With a gate this is after the release, so it is the real start of window creation and not the moment the game got there; `gate-waiting` is that moment |
| `first-frame` | first `glfwSwapBuffers` (or `Display.update`) |
| `title-screen` | first load of one of the title screen class names below |

`timeline=off` silences these six. The gate lines (below) belong to the gate and still print.
With neither a gate nor a timeline, nothing is installed at all (tested: no bridge, no transformer, no
`portal$` methods).

#### Title screen class names

Each name was checked against public mappings or API documentation, nothing is guessed. Names that differ per
Minecraft version (vanilla before 26.1 is obfuscated, with a different short class name in every release) are
not listed, so `title-screen` does not fire for vanilla instances before 26.1.

| Class (internal form) | Where it is the runtime name | Verified in |
|---|---|---|
| `net/minecraft/client/gui/GuiMainMenu` | Forge 1.9.4 to 1.13.2 (MCP names) | Forge javadocs for 1.9.4, 1.12.2 and 1.13.2, the versions between were not looked at |
| `net/minecraft/client/gui/screen/MainMenuScreen` | Forge 1.14.4 to 1.16.5 (MCP names) | Forge javadocs for 1.14.4, 1.15.2 and 1.16.5 |
| `net/minecraft/client/gui/screens/TitleScreen` | official Mojang names: Forge 1.17 and later, NeoForge, and unobfuscated 26.1 and later | Forge javadoc 1.17.1, NeoForge 1.21.1 javadoc, a Fabric 1.21.10 code sample (import line). For 26.1 and later the package `net.minecraft.client.gui.screens` was confirmed in the NeoForge 26.1 primer, `TitleScreen` itself was not read in a 26.1 source, treat it as expected |
| `net/minecraft/class_442` | Fabric and Quilt production (intermediary names), 1.14 to 1.21.11 | Yarn mapping files `class_442 -> net/minecraft/client/gui/screen/TitleScreen` on the 1.14.4, 1.16.5, 1.20.1, 1.21.4 and 1.21.11 branches |

Yarn's own name (`net/minecraft/client/gui/screen/TitleScreen`) is deliberately not matched: it only exists in
development environments. Unit tests check that it and a neighbouring intermediary name (`class_443`) do not fire.
The Forge rows come from the names in Forge's published API javadocs; that production Forge of those versions runs
with exactly these class names is from knowledge of its mappings and was not run here.

Class load is not the same as "title screen is on screen": the verifier may load the class a little earlier.

### The frame meter

`frames=FILE` counts calls to `glfwSwapBuffers` (`Display.update(boolean)` on LWJGL 2) and writes one line a second.
It needs no mod, so it works the same under vanilla, Fabric, Quilt, Forge and NeoForge. It also works with
`timeline=off`, and without a gate; the markers then stand in the file only and nothing is printed.

```
# portal-frames 1 jvm-start-epoch-ms=1790000000000
# marker jvm-start 52
# marker window-create 1234
1523 212 4.12 6.31 9.80
# gc 2523 180 2210 4096
2523 240 4.09 5.90 187.15
```

- Comment lines (`#`) come first: the JVM start as epoch milliseconds, and every launch marker as printed on stdout, so
  the file is a complete record of a launch on its own, also when nobody reads the game's output.
- `# world MILLIS` stands right before the line of a second in which a world was joined, left or changed, or the resources
  were read anew. Every game stands still then, and the launcher leaves half a minute from there out of the long pauses.
  It is told by the threads Minecraft starts for it ("Server thread", "Server Connector #N", "Netty ... Client IO #N",
  "Sound engine"), looked for once a second on the `portal-frames` thread; none of them is named by a loader or a mapping.
- `# gc MILLIS PAUSED USED MOST` stands right before the line of a second in which Java stopped the game to tidy its
  memory: for how many milliseconds, and the megabytes of heap in use then and allowed at most. Work a collector does
  beside the game ("ZGC Cycles", "G1 Concurrent GC") is not counted. The launcher tells the two kinds of long pauses
  apart by it (`portalsocial/RunNotes`).
- `# stall MILLIS GAP SAMPLE ...` is written once a picture took 250 ms or longer. The `portal-stalls` thread wakes every
  40 ms and only looks at the drawing thread when its picture is already 100 ms late, at most 8 times for one picture
  and for 400 pictures in a game. A sample is the calls, innermost first, with commas between them. When the picture waits
  for the singleplayer world, the calls are those of "Server thread". A frame limit or a hidden window is left out. The
  launcher tells from it in whose code the game stood (`portalsocial/StallNotes`).
- A data line is `MILLIS FRAMES P50 P99 MAX`. `MILLIS` is when the line was written, in milliseconds since the JVM
  started (the clock of the markers); add the header's epoch to get wall clock time. `FRAMES` is the number of swaps in
  that second. `P50`, `P99` and `MAX` are the 50th and 99th percentile (nearest rank) and the largest gap between two
  swaps in that second, in milliseconds with two decimals. Gaps are measured with `System.nanoTime()` at the entry of the
  swap, so a gap is the time one frame took from swap to swap, including the swap itself.
- Nothing is written before the first swap. A second without any swap (a stall, a loading screen that does not draw)
  is written as `0 0.00 0.00 0.00`, so stalls show up. The gap that ends a stall is counted in the second after it.
- On a normal exit the shutdown hook writes the rest as a last, shorter line. A killed process loses at most the last
  second.
- Cost on the render thread: one `System.nanoTime()`, one uncontended lock and one array store per swap. Measured by the
  unit checks on this PC (best of 7 rounds of 500,000 calls, one thread): 27 ns on Java 17, 28 ns on 21 and 28 ns on 25.
  They fail above 1000 ns. Sorting and file writes are on the `portal-frames` thread.
- Failure: a path whose folder does not exist, or a file that cannot be opened, gives one warning on stderr and the meter
  stays off. A write error later stops the meter with one warning. The game is never touched.
- Not covered: Mojang's Vulkan backend (26.2 and later) does not call `glfwSwapBuffers`, so the meter sees nothing there.
  Mods that render through another context and swap it themselves are counted too (every `glfwSwapBuffers`).

### The gate

`gate=<token>,gatePort=<port>` makes `glfwCreateWindow` (LWJGL 3) or `Display.create` (LWJGL 2) block, before
anything is created, until the launcher releases it. A fully loaded game then waits invisibly for Play.

**Channel: a TCP connection from the agent to a port the launcher listens on, 127.0.0.1 only.** A watched file
was the alternative. The socket is the more robust one:

- The connection is also the heartbeat. When the launcher process dies the operating system closes it and the
  held game sees end of stream or a reset and exits. A file would need a heartbeat file of its own, and Java 8
  has no `ProcessHandle` to watch the parent process. Tested by killing a stand-in launcher process.
- Release is immediate, no polling interval, no thread waking up to look at the disk.
- No stale state. A forgotten `go` file from an earlier launch can release the wrong game. A per-launch port plus
  a one-time token cannot.
- It is two-way: the agent tells the launcher it is waiting and when it continued.

Costs: loopback TCP must be allowed (if it is blocked the gate disables itself, see above), one port per
warm game, and the token sits on the command line (visible to the same user's processes, useless once the
launch is over; whoever connects can at most release a gate, which only lets a game open its window). A
listener bound to 127.0.0.1 only is not expected to raise a firewall prompt.

Protocol, one line each, ISO-8859-1 text, `\n` terminated:

| From | Line | Meaning |
|---|---|---|
| agent | `hello TOKEN` | sent right after connecting, in the background while the game loads |
| agent | `waiting MS` | the game reached the window creation and is held |
| agent | `expired MS` | `gateTimeout` ran out |
| agent | `released MS` | window creation continues |
| launcher | `go` | release |
| launcher | `abort` | exit the JVM with code 90, honoured until `go` was sent |
| launcher | anything else | ignored |

The same facts are on stdout: `[portal] gate-waiting <ms>`, `[portal] gate-released <ms>`, plus `gate-expired`,
`gate-aborted`, `gate-lost` when they happen. `gate-waiting` is printed once, only after the connection is
up, so a launcher that sees it can answer at once. `gate-released` is printed when the call continues, also
when `go` came early (then the two lines follow each other).

Exit codes of the JVM, distinct from Prism's 0, 1, 2 and 65:

| Code | Cause |
|---|---|
| 90 | the launcher sent `abort` |
| 91 | `gateTimeout` expired with `gateExpire=exit` |
| 92 | the launcher is gone: end of stream, reset, or the port refuses the connection |

Cannot deadlock: the wait has a deadline (`gateTimeout`, default 600 s, then `gateExpire=continue` or `exit`),
an interrupt does not open the gate but is kept for the caller, and the thread that exits the JVM starts a
watchdog first and halts the JVM after 3 s if `System.exit` hangs behind a shutdown hook. `go` before the
game is ready is remembered, `abort` before the game is ready ends the JVM at once (tested with a game that
is still "loading").

## Option reference

The agent argument: `key=value` pairs separated by commas, no spaces needed. A value cannot contain a comma.
Unknown keys and bad values give one warning each and are ignored.

| Key | Values | Default | Meaning |
|---|---|---|---|
| `timeline` | `on`, `off` | `on` | the six timeline markers. `off` and no gate: the agent does nothing |
| `gate` | token, no spaces | none | turns the gate on, needs `gatePort` too, else it is ignored with a warning |
| `gatePort` | 1 to 65535 | none | port on 127.0.0.1 where the launcher listens |
| `gateTimeout` | seconds, may be fractional, 0 to 86400 | `600` | how long the game may be held |
| `gateExpire` | `continue`, `exit` | `continue` | what happens at the timeout: carry on (after `gate-expired`, `gate-released`) or exit with 91 |
| `bridgeDir` | directory | `java.io.tmpdir` | where `portal-bridge-*.jar` is written. A launcher should point it at its own folder |
| `frames` | file path, no commas | none | turns the frame meter on, see below |

## Launcher side

### JVM arguments the launcher adds

```
-javaagent:<agent folder>\portal-agent.jar=gate=<token>,gatePort=<port>,gateTimeout=600,gateExpire=continue,bridgeDir=<agent folder>
```

For a plain timeline: `-javaagent:<agent folder>\portal-agent.jar=bridgeDir=<agent folder>`. The argument must
come before `-cp` and the main class, which is the case for `MinecraftInstance::javaArguments()` as it is built
now (`extraArguments()` already appends `-javaagent:` for component agents, line 567 to 572; the gate arguments
change per launch, so they are better added next to it than as a fixed component agent). The agent can sit
before or after other agents such as authlib-injector (tested in both orders). Use the same short (local 8-bit)
path conversion the class path gets for the jar and `bridgeDir` if the launcher's folder has non-ASCII
characters. Paths with commas cannot be passed.

### Releasing the gate (Instant Play)

1. Before starting the JVM: `QTcpServer::listen(QHostAddress::LocalHost, 0)`, take the port, make 16 random
   bytes as hex for the token.
2. Start the JVM as today. The launch script goes to stdin and the `launch` line is sent at once (the existing
   handshake in `LauncherPartLaunch`, so the game loads without waiting for Play). The gate sits later, at
   window creation, so it does not touch that protocol.
3. Accept the connection, read `hello <token>`, drop it if the token is wrong (the game then exits with 92).
   Keep the socket. `[portal] gate-waiting` on stdout (or `waiting` on the socket) means the game is loaded
   and held.
4. Play: write `go\n`. If Play came before the game was ready, write `go\n` as soon as it connects.
   Cancel before Play: write `abort\n`, or kill the process as `abort()` does now.
5. Closing the launcher needs no cleanup: the connection closes and a held game exits with 92.
6. Discard and restart the warm process when mods, config or account changed (not the agent's job).

Things the launcher must know:

- `CloseAfterLaunch` waits for the log line matching `.*Setting user.+` (`LauncherPartLaunch` constructor). That
  line is written during Minecraft startup, before the window, so with a gate it appears while the game is
  still held. Wait for `gate-released` before closing the launcher windows.
- A held game keeps its heap. Do not pre-touch the heap (`AlwaysPreTouch`) for a warm start.
- Timeline lines are on stdout (`MessageLevel::StdOut` in `LoggedProcess`), warnings on stderr. Match
  `^\[portal\] ([a-z-]+) (\d+)$`.
- No `gate-waiting` within a generous time means the hook is inert (see "Never break a launch") and the window
  was created normally. Treat the instance as not gated.

Running it by hand with the fake game:

```
java -javaagent:build\portal-agent.jar=bridgeDir=build\work -cp build\test\game net.minecraft.client.main.Main
```

## Opening the world to a friend

`World.java`. Switched on with the options `worldKey` (a file with the token in it) and `worldPort`, which the
launcher adds when the Portal account is on. The token is not on the command line, where every program of this
PC can read it: the launcher writes it to a file in its agent folder that only its own user can open, and the
agent reads that file once (at most 256 bytes, 16 to 128 letters and digits), deletes it whatever was in it,
and only then connects. A key that cannot be read or is not one leaves the world off, with one warning. (`world`,
the token itself, is still understood, for the tests.)

The agent connects to that port on 127.0.0.1, says `hello TOKEN`, and then does nothing until the launcher
sends `open`, which it does only after a friend was let in.

| From the launcher | Answer | Meaning |
|---|---|---|
| `could` | `can` or `cannot REASON` | whether `open` has a chance: a look at the world's types and at what is known already, nothing is opened or called. `no-way` when this Minecraft has no way in the agent knows |
| `open` | `port N` or `failed REASON` | open the world on 127.0.0.1, behind the door |
| `allow N` | `allowed N` or `refused N` | the launcher connects from port N of 127.0.0.1 next; let that one in, once |
| `close` | `closed` | hosting is off: close Portal's listener and everybody who came in through it |

Unasked: `world open`, `world closed`. Lines the agent does not know are ignored. When the launcher's line
closes, the agent closes everything of Portal's as `close` does: nobody can come in through a launcher that is
gone.

What `open` does is what the game's own Open to LAN does, with three differences: the listener binds to
127.0.0.1, the LAN announcer says nothing, and a door stands in front of the listener. Online-mode stays as the
game sets it, so Minecraft still checks with Mojang that whoever comes in owns the account they say they are.
The friend's connection reaches the port through the launcher (`PeerLink`), which lets a connection through
only when it logs in under the Minecraft name of the friend who was let in.

### Driven from the window's events

The opening runs on the game's own thread, between two frames, because that is where the game itself does it.
The call comes from `glfwPollEvents` (`SDL_PollEvent` from 26.3 on, and `Display.update(boolean)` on LWJGL 2), which the game calls once a
frame with OpenGL and with Mojang's Vulkan backend (26.2 on) alike; `glfwSwapBuffers` is not called under
Vulkan. That hook (`portal$poll`) is only there when worlds are on, and costs one read of a field per frame
until the launcher asks.

### The door

Nobody but the launcher may come in, not another user of this PC, not a program that forwards to the port, not
a mod that publishes it. The agent puts a handler first in the pipeline of Portal's listener (`portal-door`, a
`java.lang.reflect.Proxy` of netty's public `ChannelInboundHandler`; netty's names are the same in every
version). netty hands each new connection to that pipeline as a message before the game's acceptor takes it.
The door lets one in only when its far end is 127.0.0.1 at a port the launcher announced with `allow`, and
forgets the port when it is used. Anything else is closed at once (`Channel.Unsafe.closeForcibly()`, as netty's
own acceptor does) and the game never sees it. At most 64 ports can be announced and not used yet.

The door goes up in the hook after the game's listening method returned (`portal$bound`), on the game's thread, before
the call has returned and before anybody has been told the port; the look below puts it up if that did not
happen. Right after it stands, the agent closes every connection from the network the game already holds
(nobody may have one yet). Where the door cannot be put up, or the game's lists cannot be read, the listener is
closed again and the launcher hears `failed no-door`.

### The announcer

The game's `LanServerPinger` sends the world's name and port to the whole local network every second and a
half. With worlds on, the agent rewrites that class (a game class that extends `java.lang.Thread` and mentions
the name): the start of its `run()` asks the agent first (`portal$lan`). Portal's call to the game marks its own
thread with an inheritable thread-local, so the announcer that the game starts during the call carries the mark;
that one is interrupted before its first packet (the game's loop is `while (!isInterrupted() && ...)`) and its
socket is closed. The player's own Open to LAN announces as it always did. After the call the agent also looks
for new threads named after the announcer: they are stopped too, and one whose class was not rewritten (a mod
that renamed or replaced it) may have spoken already, so the opening fails with `announced` and is closed.

### Only on this PC, or not at all

The launcher takes `port N` to mean "on 127.0.0.1, nowhere else, and behind the door", so the agent says it
only when that has been looked at. What is enforced:

- The address is replaced for every listener on the port the agent chose (it passes the port to the game, from
  1.14.4 on), however late the game gets to listening, and for whatever starts to listen from the agent's call
  until the look described below is done. That second rule is all there is up to 1.12.2, where the game picks
  the port itself.
- A thread of the agent's (`portal-world-check`) waits up to three seconds for the listener, and then all of
  this has to hold: no announcer that the agent could not keep quiet started; the game took the address from the
  agent for that port; it answers at no other address of this PC (every address of every network card is tried
  at once, 300 ms each); none of the listeners the game holds is bound to anything but a loopback address; the
  door stands; and the port answers on 127.0.0.1.
- The look at the listeners goes through netty's names: whatever the world hands out that has the
  `(InetAddress, int)` method, its collections, and in them each `io.netty.channel.ChannelFuture` with its
  `channel().localAddress()`. One that is bound wider is closed with `channel().close()`.
- Otherwise the launcher hears `failed`: `no-world`, `not-opened` (nothing listens, or not through the agent),
  `not-checked` (the look itself went wrong), `not-local` (it listened on the network and was closed again),
  `exposed` (it listens on the network and could not be closed), `no-door`, `announced`, `lan-open` (below).
  `not-local`, `exposed`, `no-door` and `announced` hold for the rest of the world: a later `open` gets the
  same answer at once and the game is not asked again until the world is left.
- While the look runs, a second `open` waits for it instead of asking the game again. A `close` during the look
  wins: what the look finds is closed and not reported.

What a player opens themselves with Open to LAN is left as they made it, on every address. The agent notes its
port when the game listens (before anything is bound, and without ever connecting to it) and answers `open`
with `failed lan-open`: the launcher only uses a world that is on this PC alone.

Where the game's classes are in a named module that does not open their package (Forge and NeoForge from 1.17
on may be such a case, not tried), the agent asks the JVM to open that one package to the agent
(`Instrumentation.redefineModule`, through reflection, as the agent is built for Java 8). If that is refused,
the door cannot be put up and the answer is `no-door`, so hosting is not available there rather than unsafe.

Limits, so nobody reads more into `port N` than is there:

- A connection that reaches the port in the moment between the game's bind and the door is closed by the sweep
  if the game already holds it. One whose setup is still under way in netty at that moment could be missed.
  Nobody has been told the port by then, so it would have to be guessed within microseconds.
- The look from outside sees what this PC can reach at its own addresses at that moment. A PC with no network
  at all has no such address; a listener on every address would pass that part there. The door and the look at
  the game's own listeners do not depend on it.
- If the game ignores the address it was given and the agent cannot close the listener, the world stays open to
  the network until it is left. The agent has no way to take that back; it says so (`exposed`).
- After `close` the game still believes the world is published (it is the game's own flag). A later `open`
  asks it to publish again, which the game's method does without looking at that flag in every version that was
  read; not tried in a real game.

No class or method names are used. Checked on the client jars of 1.7.10, 1.8.9, 1.12.2, 1.14.4, 1.16.5, 1.18.2,
1.20.1, 1.21.1, 26.1, 26.2 and 26.4:

- The world is the subclass of `net/minecraft/server/MinecraftServer` running on the thread named
  `Server thread`. That one name is not obfuscated in any of them.
- Exactly one class has a concrete public method `(Ljava/net/InetAddress;I)V`: the listener. That is where the
  address is replaced with the loopback one, and where the door goes up when it returns.
- The method that opens the world is recognised by its shape: `(GameType, boolean) String` up to 1.12.2,
  `(GameType, boolean, int) boolean` from 1.14.4 to 26.1, `(MultiplayerScope, GameType, boolean, int)` in 26.2
  and `(MultiplayerScope, boolean, int)` in 26.4.
- The announcer's thread name starts with `LanServerPinger` in every version (the game names it so); its class
  name is that in Mojang's names and obfuscated before 26.1, which is why the rewrite looks for the text.

A world that is open no longer pauses when its owner opens the menu. That is the game's own rule for a
published world, and the launcher says so before the first friend comes in.

The checks for the rules above are in `UnitMain` (`worldTalks`, `door`, `keyFile`, `pollHooks`): a stand-in game
that really listens and hands every connection through its pipeline, the door (a stranger closed, the
announced connection let in, nonsense refused), `close` with the ones who came in and opening again, one that
listens only after the call returned, one that listens on every address whatever it is told (closed again,
`failed not-local`, and the same answer for the rest of the world), one that also keeps no list to close it by
(`failed exposed`, tried only on a PC that can reach itself at a network address), Open to LAN by the player
(`failed lan-open`, the game not asked), an announcer that asks the agent (silent) and one that does not
(stopped, `failed announced`), the key file (read, deleted, a bad one not used and deleted too), and the poll
hook on GLFW and Display. They run on
Java 8, 17, 21 and 25 with `tools/check.sh`, and in the launcher's build (the test `PortalAgent`). The stand-in that listens on every address may make Windows ask about
the firewall once; either answer is fine, the test only connects from this PC.

Not yet run in a real game with a second player; until that has been done on at least one old and one new
version, treat all of it as unproven. In particular: that every version binds inside the call, that the real
listener's pipeline takes the door where the stand-in's does, that the game's own connection in the same list
(a `LocalAddress`) is left alone as intended, and how a game behaves after its listener was closed under it.

## What was verified, and where

Runtimes: `jre-legacy` 1.8.0_51 (a JRE, only used to run), `java-runtime-gamma` 17.0.15, `java-runtime-delta`
21.0.7, `java-runtime-epsilon` 25.0.1. Windows 11. Last full run: 106 checks passed, 0 failed.

On every runtime (the whole matrix, so oldest and newest and both between):

- 90 unit checks inside that JVM: option parsing, every other class returning `null` and printing nothing,
  garbage bytes handing back the same array with exactly one warning, GLFW and Display rewritten at class file
  versions 49, 50, 51 and 52 then structure checked with the plain ASM (first instruction of each method, hook
  methods private static synthetic, only the hooks added), idempotent on its own output, loaded with the
  verifier on and run, event names (all four title screen names, the two that must not match, main classes,
  system versus game loader, exact marker format).
- Fake game scenarios: full timeline on vanilla layout, no agent argument at all (also checks the bridge jar
  lands in the temp folder), `timeline=off`, LWJGL 2, each of the five loader mains with a game loader that
  is not the system loader (and a system-defined `net.minecraft.client` class that must not count),
  mixin-style rewrite plus null-parent loader, gate hold and release, `go` before ready, timeout continue,
  timeout exit (91), abort while held (90), abort while still loading (90), nobody listening (92), launcher
  process killed while the game is held (the game exits, no window was created), bad options, gate without
  timeline, bridge unreachable from the loader, transformer failure through the JVM, another agent in both
  orders, the agent twice.
- On 17, 21 and 25 also: GLFW as a real named module, with and without hand-wired module reads.
- Transformer failure through the JVM: the fake GLFW class file claims version 99, so ASM refuses it. A second
  agent registered after the Portal agent repairs the version byte, so the JVM still loads the class.
  Result: one warning naming the class, class loaded unchanged, game runs to the end.

Overhead, measured by `build.cmd` (4000 generated classes per round, best steady round of 14, median of 5
runs with and without the agent, `timeline=on`, so the transformer is active; one run on this machine, expect
a few percent of noise):

| Runtime | Without agent | With agent | Difference |
|---|---|---|---|
| Java 8 (1.8.0_51) | 340,000 classes/s | 294,000 classes/s | -13.6 %, 0.5 us per class |
| Java 17.0.15 | 228,000 classes/s | 200,000 classes/s | -12.6 %, 0.6 us per class |
| Java 21.0.7 | 229,000 classes/s | 198,000 classes/s | -13.5 %, 0.7 us per class |
| Java 25.0.1 | 320,000 classes/s | 267,000 classes/s | -16.6 %, 0.6 us per class |

Startup cost of premain on this machine (median of 16 runs of the tiny fake game): the JDK's own `-javaagent`
machinery costs about 30 to 45 ms on 17 to 25 and 6 ms on Java 8 for any agent at all (a do-nothing agent was
measured for comparison). The Portal agent adds about 14 to 18 ms on top of that, including the
rewrite of GLFW and the first load of ASM. Two things kept it there: the JVM start time is read on a helper
thread (`ManagementFactory` alone is 30 to 40 ms on modern JDKs), and premain uses plain `java.io`, CRC-32 and no
reflection (SHA-1, `java.nio.file` and `Constructor.newInstance` each cost milliseconds of class loading).

## Limits, and what needs the real game

Not verifiable without the real game, so not claimed:

- **Forge and NeoForge early loading window.** FML's early display creates its own GLFW window during loading,
  before mods are constructed. The gate holds the first `glfwCreateWindow` call, so there it would hold at that
  point with little loaded, and `first-frame` would be that window's first frame. FML has a setting to turn the
  early window off, not checked here. Until then Instant Play on Forge and NeoForge saves less.
- **How much loads before the window** for each loader (mod discovery, Mixin setup, registries, mod
  initialisers) is the premise of Instant Play from the research notes. The fake game cannot show it.
- **Mojang's Vulkan backend (26.2 and later).** The window should still come from `glfwCreateWindow`, but a Vulkan
  swapchain does not call `glfwSwapBuffers`, so `first-frame` is probably never printed there. Not checked.
  Opening the world does not depend on it: it is driven from `glfwPollEvents`, which every backend calls.
- **`title-screen`** does not fire for vanilla before 26.1 (obfuscated names, see above), and for 26.1 and later it
  rests on the Mojang name being unchanged.
- `main-class` only knows the five main classes it was given. A loader generation with another entry class
  (for example a newer NeoForge launcher entry) gets `loader-ready` but no `main-class`.
- Only fake LWJGL, fake loaders and a fake Mixin were run. The real LWJGL jars, real Knot and ModLauncher
  class loaders and real Mixin were not.
- Java 9 to 16, Linux and macOS were not run (no such runtime or machine here). The code uses Java 8 APIs only.
  macOS needs `glfwCreateWindow` on the first thread, which is the one the gate blocks, expected to be fine.
- AOT cache and CDS behaviour with a transforming agent (JEP 483 and later) was not tested.
- Refused connections take about two seconds to be reported on Java 8 on Windows, so a dead launcher is noticed
  that much later there. Other runtimes: a few hundred milliseconds.
- `abort` after `go` is ignored, and the agent supports neither dynamic attach nor retransformation.
- An agent run by hand needs `-javaagent` before the main class, like any agent, and it must be loaded once.
