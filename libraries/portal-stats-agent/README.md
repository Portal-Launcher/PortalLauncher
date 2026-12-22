# The Portal stats agent

Portal Launcher keeps your Minecraft statistics and advancements: blocks mined, distance walked, mobs killed,
time played, every number the game counts, the ones mods add too, so you can look back at them years later.

In a world on your own computer the game writes these numbers to a file, and Portal reads that file. On a server
or a Realm the numbers are kept by the server, not on your computer. The stats agent is how Portal gets them there.
It is a small piece of Java (about 40 KB) that Portal adds when it starts the game. It is not a mod, and it works
the same with vanilla, Fabric, Quilt, Forge and NeoForge on Minecraft 1.19 and newer (we play it on Forge 1.20.1 and
NeoForge 1.21.1 before every change). On Minecraft older than 1.19 it does nothing for now: it stays out until we
have played those with it the way we play the others.

## What the agent sends

It sends one thing, and only to the server you are playing on: the request the game itself sends when you open
the Statistics screen (Esc, then Statistics). The server answers with your numbers, as it does for that screen.

It sends it:

- once, between 45 and 90 seconds after you are in the world (the exact time is picked at random);
- then every 2 hours while you stay, give or take up to 10 minutes;
- never twice within 30 minutes for the same server. Leave and come back, and it waits until 30 minutes have
  passed since it last asked. It remembers when it last asked each server, so restarting the game does not reset this.

When you open the Statistics screen yourself, that counts as asking: the agent keeps the answer, and the next
ask is 2 hours after that.

That is all. An evening of three hours on one server is two requests. The Statistics screen sends the same
request every time it is opened, so to the server the agent looks like a player who opens it now and then.

## Why this is safe

- **It is the game's own request.** The agent does not make a packet of its own: it hands the game the
  request the Statistics screen uses, and the game sends it as it always does. The server cannot tell the two apart.
- **It is rare.** Servers that limit how many packets a player may send allow hundreds every few seconds (Paper's
  packet limiter allows 500 in 7 seconds by default). The agent sends one every 2 hours.
- **Anti-cheat has no reason to notice.** Anti-cheat plugins look at movement, combat, building and packets
  sent out of order. A statistics request is what any player sends by opening a menu. We found no anti-cheat
  check that looks at it.
- **It never sends anything else.** No chat, no commands, no movement, nothing to Portal or the internet.

## What is kept

For each server, one file in the instance's folder: `.portal/stats/server-<id>.json`, where `<id>` is a code made
from the server's address. It holds:

- every statistic the server sent, in every category, vanilla and modded;
- every advancement you have done, with the time you did it (recipe unlocks are not kept, they are not achievements);
- your player id, so the numbers are filed under the right account;
- the server's name, but only for a public server you reached by name (like `play.example.com`). For an address
  (like `203.0.113.5`) or a server on your home network, nothing but the code.

The file is replaced whole each time, so it is never half written. Portal reads it after the game closes.

Nothing is kept for:

- worlds on your own computer, and worlds you open to your network (Portal reads the game's own files for those);
- a friend's world you join through Portal;
- servers on your home network found with "Scan for games";
- Realms, for now.

## If something is off

The agent is made to never get in the way of the game:

- Before it does anything it checks that the game is a version it knows, with the names it expects. If not, it
  does nothing at all.
- The game does almost none of its work. Copying the numbers out takes the game about 30 microseconds once a
  minute (about 0.2 milliseconds for a player with thousands of statistics); everything else (sorting, writing the
  file) happens on a thread of its own at the lowest priority. In a real game on a server that thread used about
  25 milliseconds of processor time in nearly two minutes.
- If anything goes wrong in the game, even once, it turns itself off until the game is closed, and writes one line
  about it to `.portal/stats/agent.log`. It never writes to the game's log or shows anything. A file that another
  program has open for a moment is only tried again.

You can turn it off:

- for every instance: turn off statistics in Portal's settings;
- for one instance: turn on "No Portal agent" in the instance's settings.

Portal also leaves it out by itself:

- when the game runs on a Java version the agent has not been checked on;
- when the agent's file is not exactly the one that came with your Portal (Portal knows its fingerprint);
- when Portal's service says to, if a problem is ever found. Portal remembers that, so it holds even when you
  start the game without an internet connection.

The launch log says, in a few words, why the agent was left out of a launch.

## For developers

- `src/main/java`: the agent. `Watch.java` holds the schedule (the constants at the top are the only numbers that
  decide when the server is asked).
- `src/main/resources/portal-stats/names.txt`: the names of what the agent reads in each Minecraft version and naming
  (obfuscated, Fabric's intermediary, Forge's SRG, Mojang's). It is written by `tools/mappings.py` from Mojang's,
  Fabric's and Forge's published mappings; the "Name table" job of `.github/workflows/stats-agent.yml` writes it
  again and fails when it differs from the one checked in.
- `src/test/java`: the checks, and a stand-in game with the same class and member names as Minecraft 26.1, which
  the checks run with the agent attached. `tools/check.sh` builds the jar and runs them.
