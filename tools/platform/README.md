# Portal and real games on Linux and macOS

The tests check the parts. This checks the whole: the file people download, opened as they open it, starting a real
Minecraft. `.github/workflows/platform-check.yml` runs it on GitHub's Linux and macOS machines, for a release or for a
finished Build run. It runs by itself once for each release, when that is published, and never on a push. It leaves the Macs
out unless they are picked by hand: GitHub seldom has one free, and players report what is wrong there. **Before a release, start it by hand** with the number of the Build run whose files will go out. Its Windows part is the walk through
the pages in every language and nothing else: the rest is checked there by the tests and by playing on it.

Actions > Linux and macOS check > Run workflow, with a release (`2.2.0`) or the number of a Build run.
Portal is one file for both kinds of Mac, Apple silicon and Intel. When GitHub has no Mac free it gives a job up after a
while without having started it.

| Part | What it does |
| --- | --- |
| `portal_check.py play` | Portal fetches Java, the game and the loader itself, then the game is followed to its title screen and into a world, and Portal's own Stop ends it |
| `portal_check.py pages` | walks through Portal's pages in each language, takes a picture of each and lists every text that does not fit |
| `portal_check.py first` | the very first start on a computer set to each language |
| `portal_check.py links` | asks the system to open the links a website has for Portal |
| `portal_check.py update` | an AppImage changes itself into a published version with its own updater, and opens again |
| `classic_check.py` | switches to the classic window in Settings and back again, on Linux and Windows |
| `check-open.ps1` | installs a Setup build on a clean Windows and tries every way Portal could fail to open (`open-check.yml`, started by hand) |
| `linux-systems.sh` | the AppImage on Ubuntu, Debian, Fedora, Arch and openSUSE, in containers |
| `fetch-package.sh` | gets the package of a release or of a Build run |

The pictures, the logs and a `results.json` are the run's artifacts. **Look at the pictures**: a game that says it
reached its title screen can still show a wrong one.

A world can be opened straight from Portal from Minecraft 1.20 on. Older games join a server on the same machine
instead, which is a world all the same.

Nothing here knows a real account or reaches Portal's service: the player is made up, accounts are switched off, and the
service's address points at a closed port.

## What it cannot see

- A real graphics card. The Linux machines draw in software, so nothing here says how fast a game runs.
- Gatekeeper's question about a downloaded app, clicked through by a person.
- Sound that is heard, a controller that is held, two graphics cards, a Steam Deck.
- Signing in with a real Microsoft account.
