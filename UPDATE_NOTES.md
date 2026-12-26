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

After 2.3.2.

### Added

- An instance's statistics say how long packs of the same size take to start on PCs with as much memory as yours. It shows
  once enough people help make Portal better, and only to people who do.
- The Statistics page for admins shows how many people use each feature, which part of Portal installs come from, how often a
  search found nothing, what kind of crash a game had, which installs, updates, sign-ins and joins failed and why, how
  many people a crash happened to, frame rates by graphics card and pack, and the downloads of each release. (website)
- You can comment on your own profile.
- Comments have replies. Press Reply under any comment on your profile or a friend's. Replies stand under the comment, and
  whoever you replied to is told in the bell.
- (website) Your account, profiles, sign-in and the admin page are in every language Portal has.
- (website) The pictures of the launcher are new, and show it in the language you read the page in.
- (website) Your profile has a new page: a large picture with you in it, your hours by year, and tabs for statistics, wardrobe,
  what you play and reviews. You edit it right on the page, and choose which badges stand beside your name.
- (website) Share your profile as a link or as a picture you can save, see it the way a friend or everyone else does, and pick
  a friend to compare with from your own profile.
- (website) In the wardrobe, skins and capes go on a figure you can turn, and that stands, walks or waves.
- (website) The Friends page has a search and can be sorted, and shows who follows you and whom you follow.

### Changed

- "Help make Portal better" is on for new players. Setup shows what is sent, with the box ticked, and you can untick it there
  or turn it off in Settings. If you said no before, it stays off. If you were never asked, Portal tells you once that it is
  on and where to turn it off, and sends nothing before that message was on the screen. Setup says what it is good for and
  what you get for it, and has a button to the page that lists everything that is sent.
- Help make Portal better also sends the frame rate, how many mods a game had, the kind of crash, what failed and why, where in
  Discover you installed something and how often a search found nothing. It never sends what you searched for. People who
  said yes before are told once, and nothing at all is sent for them until that message was on the screen.
- The admin statistics leave out Portal's own people and testers, with a switch to show everyone. While fewer than 20 people
  play in a month, shares are written as "3 of 16" and not as a percentage. (website)
- Open the profile of any Minecraft player and see their older names, skins and capes, also when they don't use Portal.
  (service) (website)
- (website) The settings of your account stand on one page with a list of its parts.
- Statistics lists swimming once, not at the surface and under water apart.

### Fixed

- On a profile, the place, "Playing since" and "On Portal since" stand next to each other, without the big gaps.
- Swimming at the surface counts as swimming now, and riding a nautilus as riding. Portal reads your worlds once more after
  the update, so what you swam before is added too.
- In a small window, the Filters button in Discover no longer lies over Favorites. In the Share window, "Stop sharing" no
  longer runs under "Manage together". Both happened in languages with longer words.
- Sizes and times are written the way your language does it, such as 3,5 GB in German, and "Vor 2 Stunden" starts with a capital
  where it stands alone.
- The search in Discover says what it searches in proper words in every language, and is never cut off.
- A single word, such as "Library" in the sidebar, no longer stays in English now and then in the other languages.
- Better words in German, Spanish, French, Japanese, Brazilian Portuguese, Russian and Chinese, such as the poses in the Wardrobe.
- (website) Many players had the face of a plain Steve though they wear a skin of their own. Faces, the figures on profiles and
  you on the home page now come from the skin Portal knows.
- The admins' count of downloads stayed empty when GitHub refused to answer at night. Portal now asks again every hour until
  it gets the day's numbers. (service)

### Removed

## For whoever works on this next

### Statistics and "Help make Portal better"

- The service and the website parts are live since 2026-12-25. The launcher part goes out with the next release.
- The help and privacy pages change by themselves once a release after 2.3.2 is out (`release.helpsFromStart` in `build.mjs`).
- The names of features, reasons and places are written down twice and have to match: `PlayLedger.cpp`, and `USE_NAMES`,
  `FAILED`, `REASONS` and `SOURCES` in the service's `src/stats.ts`. The website's words for them are in `_admin-kit.js`.
- A new kind of data needs its words first: setup (`HelpStep.qml`), Settings, the privacy page and `32-what-is-sent.md`,
  in every language, and a new note for the people who said yes (`helpGrown` in `TogetherBackend.cpp`).
- A yes given while the account can't be read waits as `help:offered` of that account (`PlayStats::answerHelp`), so it never
  undoes a no the account turns out to hold, and never goes to another account. Keep it that way: the box is ticked by
  default now.
- Setup (`HelpStep.qml`, `ReturningStep.qml`) no longer says that Portal's admin can see it: the owner's choice. It says that it
  is saved with the account, and its button opens the help page `what-is-sent`, which says who can see it. Settings and the
  privacy page say so too. Keep it in those three.
- The box in setup must not be bound to the answer. It was, and the tick came back by itself and saved a yes over a no. A no
  is kept the moment the box is unticked. `tools/dev/onboarding-run.ps1 -Only fresh` checks that it lasts.
- The message about it (`together.help.<kind>.<account>`) shows all of its words and only runs out while Portal is the window
  in front. It counts for the account it was shown to and no other. `PlayLedger::told` holds everything back until then.
- The migration deletes the counts of who came back. The next night works them out again without Portal's own people.
- An instance with many disabled mods is compared with packs of that whole size (`InstanceItem::modCount` counts them too).
- The launcher can't tell why Microsoft's sign-in page failed, so that is counted as "another reason" unless it was offline.
- Portal's own people and testers can be told apart from the day the new service is live. Older days still have them.
- The website asks the service for skins (`GET /skins`, `src/js/_skins.js`) and draws them from Mojang's picture host.
  mc-heads.net, which gives a plain Steve for some players, is left for players Portal has no skin of. A member's skin is the
  one their launcher last sent, so one changed elsewhere shows once they open Portal again.
  In the service's `main`, not live yet; put the service live first, then the website. Its own tests passed; the rest of the
  service's tests were stopped part way (the PC ran out of memory), so run them before the deploy.
- The new words in setup were built and their translations checked, but nobody has looked at the two screens yet, also not in
  German or in a small window.
- GitHub often refuses the service's question for the download counts, as it isn't signed in there (`downloadsHour` in the
  service's `src/index.ts`). `GITHUB_ID` and `GITHUB_SECRET` are set since 2026-12-26, so it asks as that
  app, with its own allowance, and players can connect GitHub. If the log says GitHub answered 401, one of the two is wrong.
  Live since 2026-12-26. The full service tests were stopped part way for it: 223 passed, none failed, the rest not run.
- The start-time comparison needs five people and fifty starts for one size of pack and memory (`GET /stats/starts`).
- "Which features make people stay" is left out on purpose until a few hundred people play. Before that it is chance.

### Words

- Say it the way the rest of Portal says it now: Delete, Save, Pin, Comments, Shared worlds, Can host. The translators'
  words are in `i18n/README.md`.
- Dates: use `Dates.say` (`launcher/qml/Portal/Dates.js`) and `DateText` (`launcher/ui/shell/DateText.h`), never a fixed
  "d MMM yyyy". A new language needs its line in both.
- The website's invite, status, statistics and crash guide pages are still English only. The account pages take their words
  from `i18n/<code>/account.json`, the admin page from `admin.json`.

- `Format.ago` is for a time that stands alone ("Vor 3 Stunden"), `Format.agoInside` for one inside a sentence. Write numbers
  with `Format.number`, never `toFixed`, which always writes a point.
- Don't put a translated word into a sentence with `toLowerCase()`: German keeps its capitals. Give every sentence whole, as
  `searchWords` in `DiscoverHeader.qml` does.
- `Tabs` with `fits: true` gives way when its words are too long. Use it wherever tabs share a line with something.
- Load Portal's own language files with `WaitingTranslator`, never a plain `QTranslator`: Qt's gives up when two threads look
  a word up at once, and that word then stays in English.
- Settings counts a language you picked as changed, on purpose: the default is "Same as this PC".

### Profiles (`launcher/qml/Portal/people/`)

- Replies need the service with migration 0047. With the older one the launcher shows comments as before, without Reply.
  A reply names the comment it stands under (`to`); replies to replies stand under the same comment. Who was answered on
  somebody else's profile is told through `newAnswers` in `GET /people/me` until they read it there.
- Comments are still written in the launcher only. The website shows them, with their replies.
- When you change what `Traits.cpp` takes out of a world, raise `kCountsAs` in `LifeKeeper.cpp`: worlds that did not change
  are not read again otherwise. `src/lived.ts` in the service counts the same list.

- The numbers under Statistics are `LifeCounts.qml`. A launcher sends its summary every three days; when that has no
  numbers yet, the service takes them from the account's own statistics (`src/lived.ts`, which counts like `Traits.cpp`:
  change both together). A friend who hides when they play shows only the week's summary.
- Known limit there: a private server that still has an old key for each instance can count twice after much more play.
  The cure is to remember, when a world is sent with `from`, that the old key has ended. (service)
- Your own profile and everybody else's are one page, `ProfilePage.qml`. Keep them the same: what only you need goes into the
  editing. The lines are written in `ProfileBanner.qml`, what is picked is in `ProfileEdit.qml`, which also holds the draft.
- "Background shadow" is kept as `pins.shadow` in the service. The website shows it and offers it too.
- Four larger designs for profile, Wardrobe and friends wait for the owner's choice. This change picks none of them.
- Names, skins and capes are always `everyone` in the service (`ALWAYS` in `people.ts`), whatever a launcher sends. Hiding is
  `hideName`/`showName` and `hideSkin`/`showSkin` in `PATCH /people/me`. The launcher part needs that service.
  It is live since December 25, 2026, and the website with it.
- A cape shows only after Portal has seen it worn, because Mojang names only the cape somebody wears. Owned capes that were
  never worn are missing. The oldest name mostly has no date.
  A date is when Portal or Crafty saw the change, so it can be late. For a player with an account, only their own launcher
  adds skins and names, not the people who look them up.
- (service) Older names, skins and capes come from Crafty (`CRAFTY_TOKEN`), for every player since December 25, 2026: asked
  when somebody opens a profile and when a member's launcher starts, at most once a week for each player, or again after an
  hour when Crafty did not answer (`src/past.ts`, migration 0046). The full service tests have not run on this.
- The service with `0041_past.sql` and the website part of the profile changes are live since December 24, 2026. The
  launcher part came with 2.3.2.
- Interests: the column `likes` in `profiles` is empty and unused, and can be dropped with the next migration. `who.likes`
  in `GET /people/me` is there only for launchers up to 2.3.1.
- Followers and Following stay shut for everyone until a launcher that knows them has saved a choice. `askLists` in
  `GET /people/me` says which are missing, `NoticeSources.qml` answers.
  The list of friends waits for the same choice, because 2.3.1 said that it is never shown.

### The website's account and admin pages

- The profile's top is `.front` in `src/css/_player.css`, the rest `src/css/account.css`. The player card is drawn in
  `src/js/_account-share.js`; a picture its site does not let a page draw with is replaced by Portal's valley.
- The admin page: Today (`_admin-today.js`), the search (`_admin-find.js`), reports one after another (`_admin-desk.js`), the
  service's state in the menu (`_admin-health.js`), saving tables as CSV (`_admin-csv.js`).
- The new statistics of the admin page have their words in `admin.json` too. A key must not end in `.other` or `.one` unless
  it is a plural: the check then asks for the other forms.
- Today and Service never count the people who make Portal and its testers. Only Statistics can, with its switch "Everyone",
  and it asks for them itself (`figures.span(span, true)`).
- People > Online shows the first 40, because the service sends no more. "New here" is left out from 500 accounts on, because
  the list comes sorted by who was here last.
- Tried with made-up accounts in the lab. Not tried: a keyboard alone, and a screen reader.

### A project's page in Discover (`DiscoverWebDescription.qml`)

- The text scrolls inside its browser. At its end the browser itself moves up and "More like this" comes after it (`past`).
  Never place anything by the browser's scroll position: it is a frame or more late.
- Tried with a mouse wheel in the lab. Not tried: a touchpad, a controller, and dragging the scroll bar.

### Friends page (`launcher/qml/Portal/friends/`)

- `FriendsPage.qml` has the list and who is picked (`pick`), `FriendLead.qml` the picture, `FriendBetween.qml` what is under
  it, `FriendWaiting.qml` the requests and invites, `FriendsBegin.qml` the page without friends.
- `FriendsView.people` gives everybody a row of their own. Without it, whoever plays the same thing is one "session" row.
- The rows' keys belong to `grip`, not to the list: a `ListView` gives the keyboard to the row it goes to.
- A friend whose Minecraft name isn't known (only with friends from Modrinth) has no figure in the picture.
- Tried in the lab with a mouse and a keyboard. Not tried: a controller, and joining a real friend's world from here.

### Comparing with friends

- Statistics are shown to friends by default. Blocks mined and such come from worlds on the player's own PC. Somebody who
  only plays on servers has hours and nothing else.

### Deleting instances

- The crash was reported by a player and never happened here in more than 40 tries. One real cause was found and fixed
  (`ComponentUpdateTask::abort`). If a report comes in again, ask for the newest files of `crashes` and `logs`.

### Updating instances (`launcher/InstanceList.cpp`)

- The test `InstanceUpdate` failed once on Linux on 2026-12-25 and passed the next time: the folder of the swap was still
  there after an update. Nobody has looked for the cause yet.

### Home (`launcher/qml/Portal/home/`)

- Home is there to get a player back into the game with one click. Next come other ways in (worlds, servers, friends) and
  anything that needs a decision. Something that does none of these belongs on another page.
- Play must not move once the page is up. That is why the row for crashes and invites is left out of `rowUnder` in
  `HomePage.qml`, why that room goes by how many packs there are and not by what is read later, and why Quick play comes
  before friends. The banner keeps room for its quiet line and its labels too, also while they are not there (`neededHeight`).
- Nothing is on Home twice: Quick play leaves out the world the banner offers, and Keep playing the packs whose worlds stand
  as pictures.
- A shared world with no instance here is not in Quick play; it is answered on the Friends page.
- What Play downloads first (`Feed::lookAtFiles`) counts only files whose size is known, and only for the pack played last.
  After a Minecraft update the sounds and pictures of the new version are left out, as most are there already.
- "Last time" (`Feed::lastVisit`) names a world only when it was the only one saved in that time and the game was closed
  soon after it. Somebody who was on a server first and in the world at the end still gets the whole time under the world.
- Quick play's lists count rows (`model: rows.length`) so that a server answering does not draw them anew.
- Open: a world kept first stays noted after its pack is deleted. A new one with the same folder names would start out first.
- The banner's dark takes its colour from the left of the picture that is showing (`HomeShade`, `Feed.colorOf`), whatever
  picture that is.
- The banner shows a screenshot of a world only when Portal is sure where it was taken (`placeKey`). For a world still
  called "New World" that is often not the case, and the banner then stays as it is.
- Home and an instance's own page can show the screenshots of the same pack at once. They share one book of stars and
  places (`bookOf` in `launcher/ui/shell/InstanceScreenshots.cpp`). Never give a page a copy of its own, or stars get lost.
- Without internet the packs to try are the ones from last time. When there are none (Portal was never online, or its
  language was changed since), your screenshots take their place, then "No connection" with Try again (`HomeShots.qml`).
  The packs come by themselves once the internet is back. Not tried: a controller, a screen reader, a real cable pulled out
  (tested with a web proxy that was switched off and on).
- Tab goes banner, Quick play and friends, then the rows below (`keysAfterPageOrder` in `HomePage.qml`).
- Open: with one pack and few screenshots, an old screenshot takes the large place beside Play, and packs to try take the
  whole row under it.
- Open: at 1000 x 700 Keep playing starts below the window when nobody is online.
- Shared worlds on Home were tried with made-up worlds in the lab, not with two real players.
- Open: "1 more" does not say what it hides. "1 more: a pack invite" would be better.
- Not tried yet: a controller, and being signed out.
- The branches `feature-upgrades` and `bug-hunt` change the same files. Whoever merges them keeps this layout and brings
  their fixes into it.

### Snow (`launcher/ui/shell/SnowField.h`, `launcher/qml/Portal/controls/WinterSnow.qml`, `Winter.qml`)

- It comes back every winter, from December 1 to January 15, by the PC's own date. The button and the switch in Settings,
  Appearance are only there then, and not with Reduce motion.
- A page gets it with one `WinterSnow {}` before its content, and with its name in `snowHere` (`Main.qml`) for the button.
  Library, instances, Discover, Wardrobe and Settings have none on purpose: people work there. With `lies: false` it only falls.
- All pages share one snow (`scene()` in `SnowField.cpp`), so it is still there on the next page. Only the page that is
  looked at moves it on.
- `Pile` is the snow itself and knows nothing of windows, `Drift` is the picture of it (`tests/SnowField_test.cpp`). What
  falls is behind the page's content, what lies there and what the mouse throws up is before it.
- There is a snowman in it: who sweeps a big heap together from both sides, with the ground beside it cleared, gets one after a
  moment (`Pile::build`). It waves, looks at a mouse close to it, and flies apart when somebody goes through it. There is one at a time.
- The hills are others every day (`Pile::shape`). Now and then there is a gust of wind.
- It takes no clicks and no hovers from what lies under it. It rests with a game or another window in front, after two
  minutes without the mouse, with Reduce motion, and without a graphics card.
- It moves some 30 times a second, and with every picture of the screen while somebody is in it (`updatePolish`).
- Not tried on a 144 Hz screen.

### 2.3.2

- The last merges went out without a full test run on all of them together: snow, statistics on profiles, and fewer calls for
  what friends said of a project (`ReviewsBackend`). Each of the first two passed on Windows and Linux on its own. Run the tests
  before the next release.

### The Christmas badge

- The service gives it with the first call a signed-in launcher makes on December 25 in New York, every year, by its own
  clock (`cameByChristmas` in `src/people.ts`). The PC's clock and time zone don't matter. It keeps the date of the first
  time, and the owner can give it too.
- A badge that turns shows one of its 48 pictures at a time. Never fade between two: it looks blurred.
- Its chest is made of the same obsidian, violet and pale stone as the other badges. Only the ribbon is red.
- Launchers up to 2.3.1 show it as "A badge", since they don't have its picture.

### Discover's collections (`launcher/discover/FrontPicks.cpp`)

- The service's collections are what players see. The launcher's copy is for when the service cannot be reached, and it
  holds the translations, so the English has to be the same in both (`migrations/0040_better_collections.sql`).
- The Christmas ones have an ID that starts with `xmas-`, the winter ones with `winter-`. The service never draws them by
  chance: `0042_holiday_curation.sql` plans both weeks. What changes in the middle of a week is in `week_changes`, and the
  hourly job does it (UTC). The launcher's own copy goes by the day on the PC (`picksFor`).
- A week with "fill" off is the whole list on every page, and "See all" shows nothing else.
- Next year's holidays need new dates in the service. The launcher's copy comes back every year by itself.
- Open: the launcher does not fetch the second file of a data pack that has its textures apart
  (`required-resource-pack`). Such data packs stay out of the collections until it does.
- Not tried: starting the game with whole collections. They were checked on the projects' pages and version lists.

## 2.3.2 (December 25, 2026)

### Added

- **Look up any player.** Friends, "Search friends or any player": type any Minecraft name to see their skin, cape,
  previous names and Portal profile. They don't need Portal.
- **Previous names, skins and capes for every player.** Everyone can see them, like on NameMC. Previous names are on the
  profile, with the day the player changed to each. Skins, capes and names are together in the profile's Wardrobe tab.
  (service) (website)
- **Hide a previous name or skin.** Press Hide on it in the wardrobe on your profile, and only you see it. Show brings it
  back. Capes can't be hidden. (service)
- **Followers.** Profiles show how many followers somebody has, and who they are. You choose who can see the list. Your
  friends and how many you have can be hidden completely.
- **Cape names.** Every official cape says what it is called and how people got it.
- **Your screenshots on Home.** With only a few packs, your best ones stand beside and under Play: the ones you starred first,
  then the ones taken in a world.
- **What you did last time.** Home says when you last played, for how long and in which world.
- **Your worlds as pictures.** Quick play on Home shows your last worlds with a picture from the game.
- **Worlds you share with friends on Home.** They stand in Quick play and say who is playing or who played last. One click
  joins or starts them.
- **Keep a world first.** Right-click a world or server in Quick play and choose "Always show it first".
- **New screenshots.** After you play, Home says how many screenshots you took. Click it to see them.
- Home says when Play has to download something first, and about how much.
- **See your world before you go back.** Point at "Continue in …" on Home and the banner shows your newest screenshot from
  that world or server.
- **Snow in winter.** From December 1 to January 15 it snows on Home, Statistics and profiles and piles up along the bottom.
  Move the mouse through it to clear it, and push a big heap together for a surprise. On Friends it only falls. The snowflake
  beside the notifications turns it off.
- **Christmas badge.** Open Portal on December 25, by New York time, and it is yours. You can get it every year. (service)
- **Christmas and winter collections in Discover,** picked by ZambieD. The Christmas ones are there on December 25, the
  winter ones from December 26 to January 3. On these days Discover shows only them. Click the name to open the profile.
- **All statistics on profiles.** A profile shows everything somebody counted: blocks mined and placed, how far they
  walked and flew, monsters killed and more.
- **Choose who sees your statistics.** Settings, Account, "Who sees your statistics": everyone, friends only or only you.
  Your profile can stay open while your statistics don't.
- **More collections in Discover,** such as "Hidden gems" and "Machines and automation".

### Changed

- **A new Friends page.** Your friends are in a list on the left. Pick one and you see them large in what they are playing,
  with Join, their profile and everything else right there. Point at Join and you step in beside them, in the skin you would
  wear in that pack.
- Under it is what the two of you share: packs you both have with the hours of each, when you last played together, friends
  you have in common, and what they did lately. "All friends" shows everybody's activity.
- Longer hints next to a button take a few short lines instead of one across the window, and an invite to a world names the pack.
- Friends in the list say "Can join" or "Can ask" when you can get into their world.
- Without friends yet, the Friends page shows how to add one and copies the link to your profile.
- **Clearer words everywhere.** About 1,900 texts in the launcher and on the website were rewritten to be shorter and
  easier to understand, in all nine languages.
- The guestbook on profiles is now called **Comments**.
- Where a player is from and since when they play, use Portal and are your friend now stand in the big card of their
  profile, with their name and badges.
- You no longer choose who sees your skins, names and capes. They are always public, except the names and skins you hide.
  (service) (website)
- Skins on profiles have two buttons, **Wear it** and **Save**. Click a skin again to see it without a cape.
- "Hold" is now **Pin** for mods, and "Worlds you keep going together" are **Shared worlds**.
- The language list only has the languages Portal is translated into.
- Older translations were read again in all eight languages, and mistakes in them corrected.
- Big numbers in Japanese, Korean and Chinese are written the way people count there.
- Dates are written the way each language writes them.
- Portal staff can't be reported, and only the owner can act on an admin or on what an admin made. (service)
- Profiles no longer show how many people somebody follows. Only you see who you follow, under "Friends and followers" in
  the menu of your profile. (service) (website)
- **Your profile is the page others see.** Edit profile no longer opens a form: you type your nickname, description and
  location right on your banner and pick the background, cape and links under it, with the rest of your profile in view. You
  can also click a line to change it. "View as" is always on top, so you can check what a friend or everyone sees.
- Profiles show the most played packs first, with friends, links and comments beside them.
- The shadow over the background of a profile takes its colour from the picture. You can turn it off when you choose your
  background, and others see it that way too. (service)
- **A better Home.** The banner shows more of its picture, and Quick play and your friends are right beside it. With three
  packs or fewer, packs you might like fill the rest of the page.
- Your week is on Home only when there is room for it. It is always in Statistics.
- Updates and low disk space are in the bell now. Home says it too when less than 2 GB is left.
- With nobody online, friends take one line on Home.
- The banner on Home is darkened in its picture's own colour and only behind the words. Portal's own scenes and your
  screenshots do it too. "Continue in ..." shows a larger
  picture of the world.
- Play stays in the same place when an update or an invite shows up.
- **Better collections in Discover.** Portal's own collections have new picks, clear names and a line on what each project
  does. The mod collections all work together on NeoForge 1.21.1.

### Fixed

- Badges looked blurred while you turned them. (website: the Christmas badge)
- "See all" on a week's collections showed other collections too, and not all of the week's. (service)
- "More like this" under a description lagged behind when you scrolled, and could cover the description when you opened a
  mod for the first time.
- "Reviews" on a mod's page could cover the install button.
- In the list of versions, "Latest" and "Release" line up with the install button, and the dots are gone.
- Comparing said that a friend shows no statistics when only their hours were there. It says now what is missing and why.
- Friends' statistics were missing in the launcher for up to three days, although the website had them. (service)
- New collections in Discover show the same day. Before, they could be a day late.
- "Compare" was on profiles that show you nothing to compare.
- A short review on a profile had a box that was much too big.
- Deleting an instance while it was still downloading could crash Portal or leave an empty instance behind.
- Home cut off text and left half the page empty with one or two packs.
- The Tab key went through Quick play on Home before it came to Play, and a pack did not show that it was selected.
- A screenshot of a menu could be the banner on Home while there was one from the game.
- Half of Home could be empty without internet. Your screenshots show there now, and it says when there is no connection. The packs come back by themselves.
- The outline around a pack in Discover was cut off at the top when you used the keyboard.

### Removed

- The switch between cards and rows on the Friends page. There is one list now.
- Up for a game.
- Interests on profiles ("Into building, redstone and farming"), in the launcher and on the website. What people had
  picked is deleted. (service)
- The ping of a server on Home. How many people are playing is still there.
