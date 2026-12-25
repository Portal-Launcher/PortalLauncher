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

- **Your newest screenshot on Home.** With only a few packs, it stands beside Play and opens your screenshots.
- **See your world before you go back.** Point at "Continue in …" on Home and the banner shows your newest screenshot from
  that world or server.

### Changed

- **A better Home.** The banner shows more of its picture, and Quick play and your friends are right beside it. With three
  packs or fewer, packs you might like fill the rest of the page.
- Your week is on Home only when there is room for it. It is always in Statistics.
- Play stays in the same place when an update or an invite shows up.

### Fixed

- Home cut off text and left half the page empty with one or two packs.
- Half of Home could be empty without internet. Your screenshots show there now, and it says when there is no connection. The packs come back by themselves.
- The outline around a pack in Discover was cut off at the top when you used the keyboard.

### Removed

- The ping of a server on Home. How many people are playing is still there.

## For whoever works on this next

### Home (`launcher/qml/Portal/home/`)

- Home is there to get a player back into the game with one click. Next come other ways in (worlds, servers, friends) and
  anything that needs a decision. Something that does none of these belongs on another page.
- Play must not move once the page is up. That is why the row for updates and invites is left out of `rowUnder` in
  `HomePage.qml`, and why Quick play comes before friends.
- The banner shows a screenshot of a world only when Portal is sure where it was taken (`placeKey`). For a world still
  called "New World" that is often not the case, and the banner then stays as it is.
- Home and an instance's own page can show the screenshots of the same pack at once. They share one book of stars and
  places (`bookOf` in `launcher/ui/shell/InstanceScreenshots.cpp`). Never give a page a copy of its own, or stars get lost.
- Without internet the packs to try are the ones from last time. When there are none (Portal was never online, or its
  language was changed since), your screenshots take their place, then "No connection" with Try again (`HomeShots.qml`).
  The packs come by themselves once the internet is back. Not tried: a controller, a screen reader, a real cable pulled out
  (tested with a web proxy that was switched off and on).
- Open: "1 more" does not say what it hides. "1 more: 3 updates" would be better.
- Open: at 1000 x 700 with no friends online, the friends panel is mostly empty.
- Not tried yet: a controller, and being signed out.
- The branches `feature-upgrades` and `bug-hunt` change the same files. Whoever merges them keeps this layout and brings
  their fixes into it.
