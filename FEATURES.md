# Features waiting for a choice

Each of these works by itself. "Take it out" says what to remove when it is not wanted.

## Profiles

**What you get.** Everybody on Portal has a page: their skin as a lit figure, their name, badges, hours, a line of their years with the firsts on it, what they are good at, packs, capes, names, and friends in common. You choose who sees each part, and "See it as" shows your page the way a friend or a stranger gets it. Everything starts at friends only.

**Where.** Your face at the bottom of the sidebar, any person's face or name, and the search bar.

**Files.** `launcher/qml/Portal/people/`, `launcher/ui/shell/PeopleBackend.*`, `launcher/portalaccount/People.*`. Service: `src/people.ts`, `src/circle.ts`, `migrations/0008_people.sql`. Website: `src/help/38-your-profile.md`.

**Take it out.** Remove those files, the loader of `ProfilePage.qml` in `Main.qml`, `People.open` where it is called, and the chip's menu in `Sidebar.qml`. A friend from Modrinth still opens the older `FriendProfile`. Every feature below that names Profiles goes too.

## Badges

**What you get.** Early supporter and Staff: things you can pick up and turn, and a small drawing of their own beside a name. Only the service gives them, and only the owner's admin page can give Staff. A tenth badge is one shape, one small drawing and one line in the service.

**Where.** On a profile, beside names, and the Profiles tab of the admin page.

**Files.** `people/Badge*.qml`, `images/badges/`, `tools/dev/art/badges/`. Service: `BADGES` in `src/people.ts`. Website: `src/js/_profiles.js`.

**Take it out.** Remove the QML files and the badges row in `ProfilePage.qml` and `PersonCard.qml`. Needs Profiles.

## Lifetime hours

**What you get.** All the Minecraft you ever played as one number, by year, with your firsts. An hour counts once, however often an instance was copied, restored or synced, and deleting an instance takes nothing away. What Portal can't be sure of, it asks.

**Where.** Statistics, and your profile.

**Files.** `launcher/lifetime/`, `people/LifeLine.qml`, `people/LifeSources.qml`, `images/firsts/`. Service: the `card` and `life` parts of `/me/later`.

**Take it out.** Remove those files, the lifetime panel in `StatsPage.qml` and the hours in `ProfilePage.qml`. Statistics is then as it was.

## Hands on the game, and away

**What you get.** How much of the time you were at the keyboard, judged by keys, clicks and sticks and not by whether you moved: reading a quest book is playing, a farm left running for an hour is not. Both count, and only you see the difference.

**Where.** Under your lifetime hours, and beside Sessions on an instance's statistics.

**Files.** `launcher/lifetime/Hands.*`.

**Take it out.** Remove those files and the first part of `LifeSources.qml`. Hours stay whole.

## Following people

**What you get.** Follow somebody without being friends. You see only what they made public, and hear about their reviews. They see who follows them and can remove anybody.

**Where.** Follow on a stranger's profile; the lists under Followers on your own profile and in the Friends page's menu.

**Files.** `people/FollowsDialog.qml`. Service: `follows` in `src/circle.ts`.

**Take it out.** Remove the dialog and the Follow button in `ProfilePage.qml`. Needs Profiles.

## Comparing with a friend

**What you get.** Both say yes first, and either can stop. Then: what the two of you did together, and three things each is good at. Never a total, never a loser. For a pack you both play, the same for that pack.

**Where.** Compare on a friend's profile.

**Files.** `people/CompareSheet.qml`, `people/Compare.js`. Service: `compares` in `src/circle.ts`.

**Take it out.** Remove those two files and the Compare button. Needs Profiles and Lifetime hours.

## Capes and names

**What you get.** Every cape you own, from Minecraft itself, and the names Portal has seen since you began. For everything older, a button opens NameMC in your browser after saying what that tells them. Portal reads nothing from it.

**Where.** On a profile.

**Files.** `people/ProfileCape.qml`, `people/ProfileNames.qml`.

**Take it out.** Remove both files and their sections in `ProfilePage.qml`. Needs Profiles.

## Reports about profiles

**What you get.** Anybody who can read what somebody wrote can report it. Three different people hide it until the owner has looked. The owner keeps it, removes it, or stops the person from writing.

**Where.** The menu on a profile, and the Profiles tab of the admin page.

**Files.** Website: `src/js/_profiles.js`, the Profiles tab in `src/pages/admin.html`. Service: `/people/:id/report`, `/admin/reports`.

**Take it out.** Only together with the text on profiles (`ProfileWords.qml`). Public words need this.

## One account page

**What you get.** Settings has one Account page. Minecraft accounts, Modrinth and offline accounts are under Connections at the top, and the Portal account below. It works without a Portal account, and old links and searches still land there.

**Where.** Settings, under Account.

**Files.** `settings/SettingsPanePortal.qml`, `now()` in `settings/SettingsSections.js`.

**Take it out.** Bring back `SettingsPaneAccounts.qml` from before the commit "One Account page with Connections" and its line in `SettingsSections.js`.
