# Update notes

What the next update of Portal brings. Everyone who changes something adds to it, and the release notes are made from it.

**If you changed something:** add it here before your work is merged into `main`, on the same branch.

- Read what is there first. If your change continues one that is listed, rewrite that line instead of adding a second one.
- Say what a player notices, in one or two plain, short sentences. Name the feature. Changes to the website and the
  service go here too, marked "(website)" or "(service)".
- Under "For whoever works on this next", say what you left: what is unfinished or untested, what to know before changing
  it, and where it lives. Take a line out once it is done.
- This file is public: no passwords, no names of players, and no security problem that is not fixed in a release yet.

**If you make the release:** write the release notes from "Next update", then move its Added, Changed, Fixed and Removed
under a heading with the version and the date, and leave the four headings empty for the next one. What is still open
stays where it is.

## Next update

After 2.3.1.

### Added

- **Look up any player.** Friends, "Search friends or any player": type any Minecraft name to see their skin, cape,
  previous names and Portal profile. They don't need Portal.
- **Previous skins, capes and names on profiles.** Portal adds them when it sees a player change them.
- **Followers and following.** Profiles show both numbers and who they are. You choose who can see the lists. Your friends
  and how many you have can be hidden completely.
- **Cape names.** Every official cape says what it is called and how people got it.
- **43 collections in Discover**, with Christmas and winter ones for the holidays.

### Changed

- **Clearer words everywhere.** About 1,900 texts in the launcher and on the website were rewritten to be shorter and
  easier to understand, in all nine languages.
- The guestbook on profiles is now called **Comments**.
- Where a player is from and since when they play, use Portal and are your friend now stand in the big card of their
  profile, with their name and badges.
- Skins on profiles have two buttons, **Wear it** and **Save**. Click a skin again to see it without a cape.
- "Hold" is now **Pin** for mods, and "Worlds you keep going together" are **Shared worlds**.
- The language list only has the languages Portal is translated into.
- Older translations were read again in all eight languages, and mistakes in them corrected.
- Big numbers in Japanese, Korean and Chinese are written the way people count there.
- Dates are written the way each language writes them.
- Portal staff can't be reported, and only the owner can act on an admin or on what an admin made. (service)
- A profile that is closed to you shows how many people that player follows, not only their followers. (service)

### Fixed

- A short review on a profile had a box that was much too big.
- Deleting an instance while it was still downloading could crash Portal or leave an empty instance behind.

### Removed

- Up for a game.

## For whoever works on this next

### Words

- Say it the way the rest of Portal says it now: Delete, Save, Pin, Comments, Shared worlds, Can host. The translators'
  words are in `i18n/README.md`.
- Dates: use `Dates.say` (`launcher/qml/Portal/Dates.js`) and `DateText` (`launcher/ui/shell/DateText.h`), never a fixed
  "d MMM yyyy". A new language needs its line in both.
- The website's account, sign-in, connect, invite, status and admin pages are still English only.

### Profiles (`launcher/qml/Portal/people/`)

- A player's history starts at the first look-up. Older history would need Crafty's OK and a token (`CRAFTY_TOKEN` in the
  service). It is built and switched off.
- Service migration: `0041_past.sql`. The service has to go first.
- Followers and Following stay shut for everyone until a launcher that knows them has saved a choice. `askLists` in
  `GET /people/me` says which are missing, `NoticeSources.qml` answers.
  The list of friends waits for the same choice, because 2.3.1 said that it is never shown.

### Deleting instances

- The crash was reported by a player and never happened here in more than 40 tries. One real cause was found and fixed
  (`ComponentUpdateTask::abort`). If a report comes in again, ask for the newest files of `crashes` and `logs`.
