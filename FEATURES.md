# Features waiting for a choice

Each of these works by itself. "Take it out" says what to remove when it is not wanted.

## Profiles

**What you get.** Everybody on Portal has a page like on a social site: they stand in their own skin in front of the pack they play most, with their name and badges, what they wrote about themselves, where else to find them, their hours by year with the firsts beside them, their packs, what they are known for, capes, names, and friends in common. You choose who sees all of it or each part in Settings, and "See it as" shows your page the way a friend or a stranger gets it. Everything starts at friends only, and friends see it without asking.

**Where.** Your face at the bottom of the sidebar, any person's face or name, and the search bar.

**Files.** `launcher/qml/Portal/people/`, `launcher/ui/shell/PeopleBackend.*`, `launcher/portalaccount/People.*`. Service: `src/people.ts`, `src/circle.ts`, `migrations/0008_people.sql`. Website: `src/help/38-your-profile.md`.

**Take it out.** Remove those files, the loader of `ProfilePage.qml` in `Main.qml`, `People.open` where it is called, and the chip's menu in `Sidebar.qml`. A friend from Modrinth still opens the older `FriendProfile`. Every feature below that names Profiles goes too.

## Badges

**What you get.** Ten badges: Portal staff, Early supporter, Years on Portal, Creator, Contributor, Guide, Bug hunter, Translator, Tester and Locksmith. Each is a thing you can pick up and turn, with a small drawing of its own beside a name. "Badges" on your page opens all of them, with what each is for and how to get it, and there you choose the five that show and their order. A new one is told to you alone. None is for hours, and none is for coming back every day.

**How they are had.** Only the service gives them. Early supporter goes by when the account was made, Years on Portal comes by itself, Creator is checked with Modrinth when somebody asks (one project with more than 10,000 downloads), the rest are given by hand on the owner's admin page. Staff can't be hidden.

**Where.** On a profile, beside names, "Badges" in the search bar, the Profiles tab of the admin page, and `/help/badges` on the website.

**Files.** `people/Badge*.qml`, `images/badges/`, `tools/dev/art/badges/`. Service: `BADGES` in `src/people.ts`. Website: `src/help/39-badges.md`, `src/js/_badges.js`, `src/js/_turn.js`, `src/js/_admin-badges.js`.

**Take it out.** Remove the QML files, `badgePicker` in `Main.qml`, the badges row in `ProfileBanner.qml` and `PersonCard.qml`, and the notice in `NoticeSources.qml`. Needs Profiles.

## Find a player

**What you get.** Type any Minecraft name and see that player, also when they never used Portal: skin, the cape they wear, the names this PC knows, and Add friend and Follow. Somebody who hides everything and somebody who isn't on Portal look the same, so the page never tells which it is. Only Mojang is asked, and only when you press Enter.

**Where.** "Find a player" in the search bar, on the Friends page and where a list of people is empty.

**Files.** `people/FindPlayer.qml`, `lookUp` in `launcher/ui/shell/PeopleBackend.*`.

**Take it out.** Remove the dialog, `findPlayer` in `Main.qml` and its rows in `CommandPalette.qml`. Needs Profiles.

## When you joined

**What you get.** "Playing since March 2014" and "On Portal since December 2026" on a profile. Mojang says the first only about the player who is signed in, so the launcher asks once and nobody can look it up about somebody else. Both have one choice of who sees them.

**Where.** On a profile, and "When you joined Minecraft and Portal" under Settings > Account > Your profile.

**Files.** `tellMinecraft` in `launcher/ui/shell/PeopleBackend.cpp`, `joined` in `people/PeopleWords.js`. Service: the part `joined` in `src/people.ts`.

**Take it out.** Remove `tellMinecraft`, the two facts in `ProfileFacts.qml` and the `joined` row in `SettingsPanePortal.qml`. Needs Profiles.

## Lifetime hours

**What you get.** All the Minecraft you ever played as one number, by year (or by month in your first two years), with your firsts. An hour counts once, however often an instance was copied, restored or synced, and deleting an instance takes nothing away. A lost or older record on this PC is made whole from your Portal account, and never shrinks it. What Portal can't be sure of, it asks, in Statistics.

**Where.** Statistics, and your profile.

**Files.** `launcher/lifetime/`, `people/LifeLine.qml`, `people/LifeCounts.qml`, `people/LifeSources.qml`. Service: the `card` and `life` parts of `/me/later`.

**Take it out.** Remove those files, the lifetime panel in `StatsPage.qml` and the hours in `ProfilePage.qml`. Statistics is then as it was.

## Hands on the game, and away

**What you get.** How much of the time you were at the keyboard, judged by keys, clicks and sticks and not by whether you moved: reading a quest book is playing, a farm left running for an hour is not. Both count, and no other player sees the difference. With a controller Portal can't read (on Windows one the game reads by itself, on a Mac any) a long quiet counts as neither, and on Linux nothing is measured.

**Where.** Under your lifetime hours in Statistics, and beside Sessions on an instance's statistics.

**Files.** `launcher/lifetime/Hands.*`.

**Take it out.** Remove those files and the first part of `LifeSources.qml`. Hours stay whole.

## Following people

**What you get.** Follow anybody without being friends. You see only what they made public, and hear about their reviews. They see who follows them and can remove anybody.

**Where.** Follow on anybody's profile; the lists behind the counts on your own profile and in the Friends page's menu.

**Files.** `people/FollowsDialog.qml`. Service: `follows` in `src/circle.ts`.

**Take it out.** Remove the dialog and the Follow button in `ProfilePage.qml`. Needs Profiles.

## Comparing with a friend

**What you get.** Any two friends can compare, without asking first. You stand on one side of a page and your friend on the other, with every number you both show between you: yours, theirs, and a bar for each. The number you point at becomes the duel at the top, with one sentence that says what the two are to each other; the light moves to whoever leads, as far as they lead, and both players act it out where they can. In total or for every hour played, for everything or for one pack you both play. Below: who was there first, and the hours year by year. Deaths have no winner.

**Where.** Compare on a friend's profile.

**Files.** `people/CompareView.qml`, `people/CompareTile.qml`, `people/CompareYears.qml`, `people/CompareFigure.qml`, `people/Compare.js`. Service: `compares` in `src/circle.ts`.

**Take it out.** Remove those files, `versus` in `ProfilePage.qml` and the Compare button. Needs Profiles and Lifetime hours.

## Capes and names

**What you get.** Every cape you wore while Portal was there, signed by Mojang so nobody can claim one they don't have, with its name, and the names Portal has seen since you began. For everything older, a button opens NameMC in your browser after saying what that tells them. Portal reads nothing from it.

**Where.** On a profile.

**Files.** `people/ProfileCape.qml`, `people/ProfileNames.qml`.

**Take it out.** Remove both files and their sections in `ProfilePage.qml`. Needs Profiles.

## Reports about profiles

**What you get.** Anybody who can read what somebody wrote can report it. Three different people hide it until the owner has looked. The owner keeps it, removes it, or stops the person from writing.

**Where.** The menu on a profile, and the Profiles tab of the admin page.

**Files.** Website: `src/js/_profiles.js`, the Profiles tab in `src/pages/admin.html`. Service: `/people/:id/report`, `/admin/reports`.

**Take it out.** Only together with the text on profiles (the fields in `ProfileEdit.qml` and what `ProfileBanner.qml` and `ProfileFacts.qml` show of them). Public words need this.

## One account page

**What you get.** Settings has one Account page. Minecraft accounts, Modrinth and offline accounts are under Connections at the top, and the Portal account below. It works without a Portal account, and old links and searches still land there.

**Where.** Settings, under Account.

**Files.** `settings/SettingsPanePortal.qml`, `now()` in `settings/SettingsSections.js`.

**Take it out.** Bring back `SettingsPaneAccounts.qml` from before the commit "One Account page with Connections" and its line in `SettingsSections.js`.

## World storage

**What you get.** A map of their own world, drawn from its files: the land from above, where the size is, and where somebody has been and for how long. Beside it every dimension with its size, what the bytes are (land, animals, players, maps, what mods keep), where most time was spent, the heaviest places with what is there and where from spawn, and what can be done about it. The shape and the sizes of the whole world come first, from the first bytes of each file; the land is drawn from spawn outwards and kept, so the next time only what changed is read. It only reads, waits while a game runs, never touches a world that is open, and does not download one that is only in the cloud.

**Pack tighter.** Minecraft leaves holes in its region files. When they add up to more than 64 MB and a twentieth of the world, one button closes them. The chunks stay byte for byte what they were: each file is written beside the old one, read back and compared, and swapped in one step, while the world is locked against being opened. It is only offered on drives that swap a file in one step also when the power goes, which memory sticks and network drives do not.

**Where.** An instance, Worlds, the menu of a world, "What takes up space".

**Take it out.** `launcher/worldspace/`, `launcher/ui/shell/WorldSpaceBackend.*`, `launcher/ui/shell/WorldMapImages.*`, `launcher/qml/Portal/world/WorldMap.qml`, `WorldSpaceSheet.qml`, `SpaceRow.qml`, `tests/WorldSpace_test.cpp`; two lines in `ShellWindow.cpp`, the menu entry in `InstanceWorldsTab.qml`. World trial uses the readers in `launcher/worldspace/`, so for the map alone keep that folder.

## World trial

**What you get.** A world tried on a newer Minecraft, or on another version of its pack, in a copy. Portal starts the copy, watches it open, and says in plain words what survived and what did not: blocks and items that would vanish, biomes, structures and dimensions the game no longer knows, mods that have no version for it, land that would be made anew. A mod the world has something of and that only the player can download has to be in the test before anything is called safe; its page is one click away. What cannot be told is said to be so. Only then it offers to change the real thing, and does exactly what it tried: a backup of the worlds, the version, the same builds of the mods, and the ones that have none switched off. The mods come as one update run, which can be undone whole. The whole change is written down before it begins, so one that was cut off goes on at the next start, and Play asks first while mods are missing. An answer holds as long as the world, the mods and the version are the ones it was made with. A trial counts in no statistics and nobody sees it.

**Where.** An instance, Worlds, the menu of a world, "Try on another version".

**Take it out.** `launcher/worldtest/`, `launcher/worldspace/WorldIds.*`, `launcher/ui/shell/WorldTrialBackend.*`, `launcher/ui/shell/WorldMove.*`, `launcher/qml/Portal/world/WorldTrialSheet.qml`, `TrialNote.qml`, `tests/WorldTrial_test.cpp`; the lines with `isTrial` in `BaseInstance.h`, `Application.cpp`, `MinecraftInstance.cpp` and `RuntimePrepare.cpp`; `modsMissing` and `worldMods` in `launcher/playflow/` and `ShellPlay.cpp`; the menu entry in `InstanceWorldsTab.qml`.

## One copy of each mod

**What you get.** A mod that several instances use is on the disk once, and Settings shows the space that really frees. Nobody can change such a file for the others by accident: writing into it is refused by the drive, and deleting or replacing it in one instance leaves the rest as they are. When a stored file turns out changed or damaged and is put right, what was there is kept in `kept-files`, the bell says so, and Settings shows it for as long as it is there. Without a connection a damaged file waits, and is fetched when there is one again. Where a drive cannot do that, every instance keeps a copy of its own and Settings says why.

**Where.** By itself. Settings, Storage, "Shared mods" and "Check stored files".

**Take it out.** The sharing was there before. What is new is `launcher/store/StoreGuard.*` and the calls to it in `StoreFiles.cpp`, `StoreTakeIn.cpp` and `StoreKeeper.cpp`. Without it files are shared as before and not guarded.

## Housekeeping

**What you get.** Old downloads, and Minecraft versions, libraries, sounds and Java that no instance has needed for two weeks, go by themselves, and Settings says what went, when, and what is next. Only things Portal fetched and that are still exactly what it fetched, never anything a player made or added, never while a game runs or without a connection to fetch it again, and nothing an instance needs that is not there right now, such as one on a drive that is not plugged in.

**Where.** Settings, Storage, Housekeeping. One switch.

**Take it out.** `launcher/care/`, `tests/Housekeeping_test.cpp`; its lines in `SettingsStorage.*`, `ShellWindow.cpp`, `InstanceList.cpp` and the group in `SettingsPaneStorage.qml`.

## Offline

**What you get.** Without a connection everything on the PC works at once. A game that has been played starts, under the player's own name, and Portal says that servers may not let them in. Pages show what was last known: searches that were made before, project pages, creators, changelogs, version lists. Installs and mod updates that were under way wait and go on by themselves. One mark at the top says that there is no internet, that nothing answers, or that the network wants somebody to sign in first, and a click finds out why.

**How it knows.** `launcher/net/Online.*` listens to Portal's own requests and to the system. When one gets no answer it says hello to three servers, one of them Microsoft's, and within five seconds it is known whether that was the line. Only when none of them answers does a game start without signing in. For other code: `Net::Online::silent()` before asking a server, `Net::Online::cameBack` to fill in what was missing, and `Discovery::fetchKept()` for anything that is only read.

**Where.** Everywhere. Settings, Network has the check.

**Take it out.** Make `Net::Online::silent()` answer false: everything then asks and waits as before.

## Notifications

**What you get.** One bell. News about the same thing is one line that changes, not ten. What needs somebody is on top, what is only good to know waits below, and nothing speaks up during a game: afterwards one line says what happened. What was seen or put away does not come back, also after a restart. While Portal is not in front a message goes to the desktop, also on Linux desktops that have no icons beside the clock, and a press on it leads to what it was about.

**For other code.** `Portal::NoticeCentre`, or `Notices.post({...})` in QML; how is at the top of `launcher/ui/shell/NoticesBackend.h`. Group by what the person would do about it, and say nothing as long as it is not known.

**Where.** The bell at the top.

**Take it out.** `launcher/notices/`, `launcher/ui/shell/NoticesBackend.*`, `launcher/qml/Portal/shell/NoticeSources.qml`, `NotificationsPopover.qml`, `tests/NoticeBook_test.cpp`, `tests/DesktopNote_test.cpp`, and the bell in `TopBar.qml`. `launcher/ui/shell/DesktopNote.*` stays as long as `TogetherBackend.cpp` uses it.

## Worlds that friends keep going together

**What you get.** A world that does not depend on one PC. Its owner picks who may play it and who may also carry it on. Whoever opens it first that evening has it, everybody else joins them, and when they stop, the others get the new save, straight from PC to PC. Exactly one PC has it at a time, also when one loses power in the middle: then nobody goes on by themselves until somebody decides to, and what the lost PC built comes back as a world of its own. Every evening can be gone back to.

**What it needs.** Two PCs that are on at the same time to hand a save over. Portal keeps no world, so somebody who plays while everybody else is off gives the evening on once one of them is on together with them.

**Where.** An instance, Worlds, the menu of a world, "Keep it going together"; the Friends page, "Worlds you keep going".

**Files.** `launcher/worldkeep/`, `launcher/portalaccount/Keep*`, `SharedWorld.*`, `launcher/ui/shell/SharedWorlds.*`, `launcher/qml/Portal/friends/SharedWorld*.qml`, `WorldWords.js`. Service: `src/keeps.ts`.

**Take it out.** Remove those files, the section in `FriendsPage.qml`, the cards and the menu entry in `InstanceWorldsTab.qml`, and `worldsAtStake` in `ShellLibrary`. Worlds already shared stay on every PC that has a copy, as ordinary worlds.

## Playing on while everybody is away

**What you get.** With Google Drive connected, the newest evening of a shared world also waits there, so a friend can carry it on while every other PC is off. It goes there by itself after an evening, only what changed, and stops at 2 GB of free room. It is sealed on your PC with a key only the launchers of people in that world have. Coming into a world needs no connection; carrying it on does. An evening somebody went on without can be put back for 30 days, by the owner.

**Where.** Asked for the first time it is needed, on a shared world. Account, Connections shows the address and how much lies there, and takes it away again.

**Files.** `launcher/portalaccount/GoogleDrive.*`, `Shelf.*`, `launcher/worldkeep/Vault.*`, `friends/DriveDialog.qml`, `DriveLeaveDialog.qml`, `settings/SettingsDriveRow.qml`, `tests/Shelf_test.cpp`, `FakeGoogle.h`. Service: `keep.key`, `keep.put`, `keep.places` in `src/keeps.ts`. The three `PORTAL_GOOGLE_DRIVE_…` build keys, see `docs/api-keys.md`.

**Take it out.** Leave the three keys empty: nothing of it is shown, and worlds travel from PC to PC as before. For good: those files, `drive()` in `KeeperHost`, and what `Keeper` does with `m_shelf`. Needs the feature above.

## Looking after a pack together

**What you get.** The owner of a shared pack picks friends who look after it too. They change the pack in their own instance and send what is different, with a line why. For each friend the owner chooses:

- *Can suggest* (what a friend gets first). The owner takes all of it or single mods. Portal fetches exactly those files from Modrinth, checks that the pack still starts, and makes the version.
- *Can change it.* The change goes to everybody who plays the pack, also while the owner is away. Members get it the way they get the owner's own updates, with the name of who changed what. The owner is told, can take single changes out again, and can take the right away: what is in no version yet then stops counting. The same happens when the friendship ends, or that account is suspended or deleted.

When two people changed the same mod, both sides are shown and somebody chooses; nothing is overwritten. What somebody sent together goes in together or not at all. Every version says who changed what. Before a change goes out, Portal tries whether the pack would still start with it, and says so when it could not find out. The owner can go back to an earlier version: Portal asks Modrinth what that version had, shows what changes, and makes a new version of it, so that can be undone too.

**What it can't do.** Modrinth knows one owner per pack and nobody beside them. Who looks after it is therefore on a list of Portal's, which the pack itself names, so friends find it once they have the owner's next version of the pack. What a friend changes directly is kept by Portal's service, so friends who play the pack in the Modrinth App only get it with the owner's next version. Should a push of the owner's break off halfway, friends' changes go over the last version that is complete, so nobody waits for the owner to try again. Only files on Modrinth, by id and hash; CurseForge files and loose jars can only come from the owner. When Portal gives no answer, or somebody is signed out of it, Play leaves a pack with friends' changes as it is, also when the owner has a newer version, because nobody can say then which of those changes stay. The player is told, and can update by hand; the window shows what goes.

**The owner of Portal can change this.** Letting a friend change a pack without a yes puts programs on other people's PCs, so it is given by name and never by itself. To have suggestions only: remove "Can change it" from the choice in `PackCrewDialog.qml`, and have `let` in `src/packs.ts` refuse it.

**Where.** A shared pack, "Look after it together"; the bell when something waits.

**Files.** `launcher/portalsocial/PackChanges.*`, `PackLive.*`, `launcher/ui/shell/PackCrew.*`, `launcher/qml/Portal/friends/PackCrewDialog.qml`, `PackChange*.qml`. Service: `src/packs.ts`.

**Take it out.** Remove those files and the buttons in `SharedPackCard.qml`, `ShareManageView.qml` and `PackUpdateDialog.qml`. Test versions and help from a friend go too.

## Test versions of a pack

**What you get.** A mod tried beside the pack: an instance of its own, with your settings and without your worlds, that only those get who press "Try it". Whoever starts it picks who may, everybody or some friends. Only they, the owner of the pack and friends who may change it can put something into it, and everybody who tries it sees what is new, and from whom, before it goes in. A world can be copied into it; the one of the pack is never opened. You see what differs, then bring it into the pack or throw it away, and anybody can leave the test again.

**Where.** A shared pack, "Look after it together", Tests; the page of the test instance says what it is and what is new in it.

**Take it out.** Remove the Tests tab in `PackCrewDialog.qml`, `TestAddDialog.qml`, `TestNewsDialog.qml` and the row "test" in `InstanceOverviewTab.qml`. Test instances stay as ordinary instances. Needs "Looking after a pack together".

## Help from a friend

**What you get.** When a pack crashes or runs badly, a friend can look at it from their own launcher. You see every line they will read, and take out what you like. Portal compares it with how the pack runs for them, names the likely cause, and they send back what to change. Each change waits for your press. What help changed stays on the instance's page until you keep it or undo it, also after you played or closed Portal. Long pauses are measured while you play, told apart from Java tidying up its memory, and loading a world is not one of them. Friends with the same pack can be asked how it runs for them, so the cause is found by comparing; they too see every line first and can take it back. No log, no file names and no folders are ever sent.

**What stays here.** The numbers of the last 20 games are in `portal-runs.json` in the instance's folder. They are measured on every start, they are not part of the statistics, and they leave this PC only as a line you saw and sent. What a friend's help changed, and what was there before, is in `portal-help-undo.json` beside them until you keep it or undo it.

**Where.** The crash on an instance's page, "Ask a friend"; the menu of an instance; "Offer help" beside somebody who looks after a pack with you.

**Files.** `launcher/portalsocial/HelpReport.*`, `HelpNotes.*`, `RunNotes.*`, the frame meter in `libraries/portal-agent`, `launcher/ui/shell/HelpDesk.*`, `launcher/qml/Portal/friends/HelpDialog.qml`. Service: the calls for help in `src/packs.ts`.

**Take it out.** Remove those files, `helpRequested` in `ShareFlow.qml`, the row "helped" in `InstanceOverviewTab.qml` and the three places above.

## The launcher in the look of Discover

**What you get.** The other pages are built like the new Discover front page: large pictures, condensed titles, parts that stand on the page instead of in boxes, more air. The sidebar, the colours, the words and everything a player can do are the same. A state is said in words, with no small circles, and a pack's logo is beside its name and never on its cover.

- **Home.** The pack you last played as one large picture with Play on it, Quick play and friends beside it, then Keep playing. With few packs, your newest screenshot and packs to try fill the free places; the week shows when there is room.
- **Library.** Larger covers with the name under them. A pack that runs says "Playing now".
- **Covers.** A pack shows the full picture from its own page. A pack without one gets one of fourteen painted places, one that fits its name where the name says something: a workshop for a machine pack, a dark forest for a frightening one, and keeps it.
- **An instance's page.** A taller banner, and an overview without boxes. Content has larger pictures and names in its rows, and says "Everything is up to date" as a plain line. A log with nothing in it says so and offers Play.
- **Statistics.** Your hours over the picture of the pack you played most.
- **Settings.** The facts of a section on the page itself; the theme choice shows today's Home.
- **Wardrobe.** The skin's name set large beside the stage.
- **Friends.** The game most worth joining leads the page as a wide picture: the friends who are in it stand there, with how long they have played and one violet Join. An invite to that pack is answered there too, and is not asked a second time beside it. Friends stand two to a line where there is room, with larger faces. Shared worlds and packs lie open on the page, a world with its picture, name, state and Play together, and their windows use the same faces and headings.
- **While a page loads.** Its place has the shape the page will open in, and a tab that is half built is never seen.
- **Dialogs.** A larger title and more air, every one through one shared part. The preview of a copy shows the cover the copy will have.
- **First-run setup.** Each step stands in a painted place instead of on plain black, and one night passes on the way: evening at sign-in, dusk, stars, a workshop at night, and morning at your first instance. The titles stay on one line from step to step.
- **Keyboard.** Enter presses the sidebar, the tabs, Play and the buttons of an instance, as Space does. Search finds the Statistics page.

**Where.** Home, Library, Statistics, Settings, Wardrobe, Friends and its shared worlds, an instance's Overview, Content, Statistics and Logs, first-run setup, and every dialog.

**Files.** `launcher/qml/Portal/home/`, `library/`, `stats/`, `settings/`, `wardrobe/SkinDetails.qml`, `instance/InstanceHero.qml`, `instance/InstanceOverviewTab.qml`, `instance/InstanceContentTab.qml`, `instance/InstanceLogsTab.qml`. Shared: `controls/Scenes.qml`, `controls/scenes/`, `controls/InstanceArt.qml`, `controls/PackIcon.qml`, `controls/SectionHeading.qml`, `controls/Dialog.qml`. Setup: `onboarding/SetupBackdrop.qml`. Friends: `friends/`, with `friends/IconPoint.qml` new. While loading: `shell/PageSkeleton.qml`. The full pictures: `launcher/ui/shell/InstancePackArt.*`.

**Take it out.** Each page has commits of its own, named after it ("Statistics…", "Settings:…", "Wardrobe:…", "Instance page:…", "Overview:…", "Content and Logs:…", "Dialogs:…", "Setup:…", "Friends:…", "Shared worlds: the card…", "Loading:…", "Search:…", "Sidebar:…", "Enter presses…"): revert those, newest first. Home and Library go together with "Whole launcher: Home and Library…". For the covers alone, change `Scenes.qml` and `scenes/`; every page asks that one file.

## Discover's front page

**What you get.** Discover opens on a page that is new every day: five projects at the top with their own pictures, what is rising (grew at least twice as fast as others its size), what goes with a pack you play, collections with a cover and a line on why each project is in there (a whole one can go into favorites or an instance in one step), what is new and already loved, and quiet favorites. A section with nothing to say is left out. When a site cannot be reached, the sections it feeds stay as they were yesterday and are tried again half an hour later. Everything knows what you have: installed, update waiting, queued. The page is there at once from what was saved, also offline.

Portal has 37 collections of its own, up to three of each kind a week. Nine more are by ZambieD: four for Christmas, on December 25 alone, and five for winter, from December 26 to January 3. On those days every page shows all of them and nothing else.

**Where.** Discover, below the search, until you search or filter. The search is as it was.

**Files.** `launcher/discover/FrontPicks.*`, `FrontPlan.*`, `launcher/ui/shell/StorefrontBackend.*`, `launcher/qml/Portal/discover/store/`. Service: `src/shelf.ts`, `src/rising.ts`. Website: the admin page's Discover tab, `src/js/_shelf.js`.

**Take it out.** Remove those files and `StorePage` in `DiscoverPage.qml`; Discover then opens on its list of results. Without the service only "Rising", ratings and what the owner chose are missing; the rest is worked out on the PC.

## Whole lists, collections and creators' pages

**What you get.** "See all" opens a section as a page. A collection opens with all it holds. A maker's name, on the front page or a project's page, opens everything they made.

**Where.** `store/StorePlace.qml`.

**Take it out.** Remove `StorePlace.qml`, `StorePerson.qml` and `openPlace` in `DiscoverPage.qml`. Needs the front page for sections and collections; a creator's page works without it.

## Following creators

**What you get.** Follow whoever makes what you like. Their next release is on the front page and in your notifications. Nobody is told, no account is needed, and with a Portal account the list is on all your PCs.

**Where.** The Follow button on a creator's page and beside the maker on a project's page.

**Files.** `launcher/ui/shell/CreatorsBackend.*`, `store/StoreFollow.qml`, `store/StoreReleases.qml`, `store/StoreCreator.qml`.

**Take it out.** Remove those files and their lines in `ShellWindow.cpp`. The front page then has no releases.

## Ratings and reviews

**What you get.** Loved it, Liked it or Not for me, up to three words, and a text. One answer for each person and project, after half an hour of play, for everyone, friends or nobody. "8 in 10 recommend it" from ten answers on. Reviews by friends and followed people come first, and what they loved is on the front page. A maker answers each review once. Three reports hide a text until the owner has looked.

**Where.** The Reviews tab on a project's page, and "What did you think of it?" in an instance's menu.

**Files.** `launcher/discover/ReviewWords.*`, `launcher/ui/shell/ReviewsBackend.*`, `launcher/qml/Portal/discover/reviews/`. Service: `src/reviews.ts`, `migrations/0009_discover.sql`. Website: Reviews and Makers in the admin page's Discover tab.

**Until the service has it.** The Reviews tab, the question on an instance and every call about reviews wait until the service has answered `GET /discover` once. With a service that does not know that address nothing about reviews shows, and Rising and the ratings are left out.

**Take it out.** Remove those files, the Reviews tab in `DiscoverProject.qml` and `openReview` in `InstancePage.qml`. The front page loses its row from people you know and the ratings.

## Goes well with it

**What you get.** Under a project's description, others that share the mods that make it what it is, or that packs with it also carry.

**Where.** `store/StoreRelated.qml`, `StorefrontBackend::related`.

**Take it out.** Remove `StoreRelated.qml` and its two uses in the description files.
