# Portal's own API keys

Portal signs in with Microsoft, talks to CurseForge and uploads screenshots to Imgur with API keys. Until Portal has
its own, it uses Prism Launcher's, which are in `CMakeLists.txt` and which Prism asks forks to replace. CI passes
Portal's own keys in from repository secrets: each secret that is set replaces Prism's key in that build, and each one
that is not leaves Prism's in place and puts a "Prism Launcher's key in use" warning on the run. Nothing breaks while
the keys are on their way, and each one takes over in the next build after you add its secret.

| Secret | What it is |
| --- | --- |
| `PORTAL_MSA_CLIENT_ID` | Application (client) ID of Portal's Microsoft app |
| `PORTAL_CURSEFORGE_API_KEY` | Portal's CurseForge API key |
| `PORTAL_IMGUR_CLIENT_ID` | Client ID of Portal's Imgur app |

Add each one at **Settings > Secrets and variables > Actions > New repository secret** on GitHub. Paste the value
exactly, with nothing before or after it. GitHub hides secrets in build logs, and pull requests from forks never see
them.

Once all three secrets are set, empty the three values in `CMakeLists.txt` so Prism's keys are gone for good. A build
without a Microsoft key cannot sign in, one without a CurseForge key gets no answer from CurseForge, and one without
an Imgur client ID hides "Upload to Imgur".

To build on your own machine with a key, pass it to CMake, for example
`cmake --preset default -D Launcher_MSA_CLIENT_ID=<your client ID>`. In the launcher, Settings > Network has
"Microsoft application ID" and "CurseForge API key", which set a key for one machine: the easy way to try a new key
before it goes into a release.

## 1. Microsoft sign-in (`PORTAL_MSA_CLIENT_ID`)

Two parts: register the app with Microsoft, then ask Mojang to allow it. Mojang reviews every app made since 2023 by
hand and gives no time for it, so start early. Until Mojang approves it, a sign-in with the new ID gets as far as Xbox
and then fails at Minecraft's step. So add `PORTAL_MSA_CLIENT_ID` as a secret only after Mojang has approved the app
and you have signed in with it yourself (see "Switching over"): the next build after that signs everyone in with it.

### Register the app

1. Go to <https://entra.microsoft.com> and sign in with the Microsoft account that should own Portal's app.
2. Open **Applications > App registrations** (in some layouts **Entra ID > App registrations**) and press
   **New registration**.
3. Fill it in:
   - **Name:** `Portal Launcher`
   - **Supported account types:** **Personal Microsoft accounts only**. Minecraft accounts are personal accounts, and
     Portal signs in through Microsoft's `consumers` endpoint.
   - **Redirect URI:** platform **Public client/native (mobile & desktop)**, address `http://localhost`
4. Press **Register**. Copy the **Application (client) ID** from the page that opens: that is `PORTAL_MSA_CLIENT_ID`.
5. Open **Authentication** and:
   - under **Mobile and desktop applications**, add a second redirect URI, `http://127.0.0.1`
   - set **Allow public client flows** to **Yes** (the launcher's "sign in with a code" and the website's Microsoft
     sign-in need it)
   - press **Save**
6. Optional, under **Branding & properties**: logo, home page `https://portallauncher.com`, privacy statement
   `https://portallauncher.com/privacy`. This is what players see on Microsoft's sign-in page.

Portal needs no client secret and no certificate: it is a desktop app, and Microsoft treats its ID as public.

### Ask Mojang to allow it

Open <https://aka.ms/mce-reviewappid> while signed in, and give the Application (client) ID from step 4. Text you can
paste where the form asks what the app is and how it uses Minecraft's services:

> Portal Launcher is a free, open-source (GPL-3.0) launcher for Minecraft: Java Edition on Windows, macOS and Linux,
> built on Prism Launcher and focused on playing modpacks with friends. Website: https://portallauncher.com. Source:
> https://github.com/Portal-Launcher/PortalLauncher.
>
> Players sign in with their own Microsoft account in their browser (authorization code flow with a localhost
> redirect, or the device code flow). The launcher then uses Xbox Live user authentication, XSTS for
> rp://api.minecraftservices.com/, and api.minecraftservices.com to check that the player owns Minecraft: Java Edition,
> read their profile and skin, and start the game with their own session. Portal's account service
> (api.portallauncher.com) uses the same sign-in only to learn which Minecraft account a player is, so their friends
> list can be tied to it. Tokens stay on the player's computer; the service never stores or passes on a Microsoft or
> Minecraft token. Portal does not sell or offer access to accounts, does not ask for passwords, and does not change
> anything on a player's account beyond what the official launcher does (for example, setting their skin or cape when
> they ask).
>
> We are moving off the Prism Launcher client ID, which Prism asks its forks not to use, to an app registration of our
> own.

### Switching over

- Every player who is already signed in has to sign in once more after the first release with the new ID: the
  launcher sees that the ID changed and asks again. Before launch is the cheapest time to do it.
- Set the same ID as `MS_CLIENT_ID` on the portal-api worker (`wrangler secret put MS_CLIENT_ID`, or the worker's
  settings in the Cloudflare dashboard) when that release goes out. Until then the website's Microsoft sign-in keeps
  using Prism's ID.
- To try it first: once Mojang approves, paste the ID into Settings > Network > Microsoft application ID in your own
  launcher, sign in again and start a game. Clear the field afterwards (you will sign in once more then too).

## 2. CurseForge (`PORTAL_CURSEFORGE_API_KEY`)

CurseForge (Overwolf) hands out keys after reviewing an application, and emails the key when approved.

1. Read the [3rd party API terms](https://support.curseforge.com/en/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions);
   the form asks you to accept them.
2. Fill in the application form from CurseForge's
   [API key article](https://support.curseforge.com/support/solutions/articles/9000208346), at
   <https://forms.monday.com/forms/dce5ccb7afda9a1c21dab1a1aa1d84eb?r=use1>.
3. When the key arrives by email, add it as `PORTAL_CURSEFORGE_API_KEY`. It starts with `$2a$10$`; paste all of it.

Text you can paste where the form asks about the project and how it uses the API:

> **Project:** Portal Launcher, a free, open-source (GPL-3.0) Minecraft: Java Edition launcher for Windows, macOS and
> Linux, built on Prism Launcher. Website: https://portallauncher.com. Source:
> https://github.com/Portal-Launcher/PortalLauncher. It has no ads and nothing to buy.
>
> **How it uses the API:** players search and browse CurseForge modpacks, mods, resource packs, shaders and data
> packs inside the launcher, open full project pages, and install and update them. Downloads use the file download
> URLs the API returns. Files whose authors
> have turned off third-party distribution are never downloaded by the launcher: the player is sent to the file's page
> on curseforge.com to download it there, as in Prism Launcher.
>
> **Server load:** requests come from players' own launchers, with one key built into each release. Each file is
> stored once on a player's disk however many of their instances use it, so it is not downloaded again for each
> instance.
>
> **Why a new key:** Portal currently ships with Prism Launcher's key, which was issued to Prism, and CurseForge asks
> derivative works to use their own.

The form may also ask for expected users or requests; give your own current numbers.

## 3. Imgur (`PORTAL_IMGUR_CLIENT_ID`)

The least urgent: it only powers "Upload to Imgur" on the Screenshots page.

1. Sign in to Imgur and open <https://api.imgur.com/oauth2/addclient>.
2. Fill it in:
   - **Application name:** `Portal Launcher`
   - **Authorization type:** **Anonymous usage without user authorization** (uploads are anonymous; Portal never
     signs in to Imgur)
   - **Authorization callback URL:** leave empty if the form allows it; otherwise `https://portallauncher.com`
   - **Application website:** `https://portallauncher.com`
   - **Email:** the address you want Imgur to write to
   - **Description:** `Lets players of Portal Launcher, an open-source Minecraft launcher, upload their own game screenshots to Imgur anonymously.`
3. Copy the **Client ID** it shows (the client secret is not needed) and add it as `PORTAL_IMGUR_CLIENT_ID`. You can
   find it again at <https://imgur.com/account/settings/apps>.
