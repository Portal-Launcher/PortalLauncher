# API keys

Portal talks to three outside services with keys that belong to whoever builds it:

| Key | What it is for | Without it |
| --- | --- | --- |
| Microsoft client ID | Signing in with a Microsoft account, and so playing Minecraft at all | Nobody can sign in |
| CurseForge API key | Searching, installing and updating anything from CurseForge | CurseForge does not answer |
| Imgur client ID | "Upload to Imgur" on the Screenshots page | The button is hidden |

**If you fork Portal and ship your own builds, get your own keys.** Each service ties a key to one application and
can revoke it if it is misused, so builds that share a key share the risk. Mojang and CurseForge also want to know
who is calling their services.

## Where a key goes

A key reaches a build in one of three ways. The first one that has a value wins.

1. **GitHub Actions secrets.** The build workflow (`.github/workflows/build.yml`) passes these to CMake in the
   configure step and nowhere else:

   | Secret | CMake option |
   | --- | --- |
   | `PORTAL_MSA_CLIENT_ID` | `Launcher_MSA_CLIENT_ID` |
   | `PORTAL_CURSEFORGE_API_KEY` | `Launcher_CURSEFORGE_API_KEY` |
   | `PORTAL_IMGUR_CLIENT_ID` | `Launcher_IMGUR_CLIENT_ID` |
   | `PORTAL_GOOGLE_DRIVE_CLIENT_ID` | `Launcher_GOOGLE_DRIVE_CLIENT_ID` |
   | `PORTAL_GOOGLE_DRIVE_CLIENT_SECRET` | `Launcher_GOOGLE_DRIVE_CLIENT_SECRET` |
   | `PORTAL_GOOGLE_DRIVE_API_KEY` | `Launcher_GOOGLE_DRIVE_API_KEY` |

   Add them at **Settings > Secrets and variables > Actions > New repository secret** in your repository. Paste the
   value exactly, with nothing before or after it. GitHub hides secrets in the build log, and pull requests from forks
   never see them. A secret that is not set leaves the default from `CMakeLists.txt` in place and puts a "Default API
   key in use" warning on the run.

2. **The CMake command line,** for a build on your own machine:

   ```sh
   cmake --preset default -D Launcher_MSA_CLIENT_ID=<client ID> -D Launcher_CURSEFORGE_API_KEY='<key>' -D Launcher_IMGUR_CLIENT_ID=<client ID>
   ```

   Put the CurseForge key in single quotes: it contains `$` signs.

3. **The defaults in `CMakeLists.txt`**, under `# API Keys` (and `Launcher_IMGUR_CLIENT_ID` a little above it). To
   build without any keys, set them to `""`.

The launcher's own **Settings > Network** also has "Microsoft application ID" and "CurseForge API key". They change
the key on that one computer only, which is the easy way to try a new key before you build it in. Changing the
Microsoft one means signing in again.

## Google Drive

Lets players keep the worlds they share with friends in their own Google Drive. Without these three values a build
simply doesn't offer it. It costs nothing, and the project needs no billing account.

1. Go to <https://console.cloud.google.com> and make a project named after your launcher.
2. Under **APIs & Services > Library**, turn on the **Google Drive API**.
3. Under **Google Auth Platform**, fill in the app's name and your address, choose **External**, and under
   **Data access** add the one scope `https://www.googleapis.com/auth/drive.file`. It only covers files the launcher
   made itself, and needs no review by Google.
4. Under **Audience**, press **Publish app** until it says **In production**. While it says **Testing**, everybody is
   signed out again after seven days.
5. Under **Clients**, create one of the type **Desktop app**. Its client ID and client secret are the first two values.
6. Under **APIs & Services > Credentials**, create an **API key**, and limit it to the **Google Drive API**. That is the
   third value.

## Microsoft sign-in

Two parts: register an app with Microsoft, then ask Mojang to let it use Minecraft's services. Mojang reviews every
new app by hand and gives no time for it, so start early. Until Mojang approves an app, sign-in with it gets through
Microsoft and Xbox and then fails at Minecraft's step.

### Register the app

1. Go to <https://entra.microsoft.com> and sign in with the Microsoft account that should own the app.
2. Open **App registrations** (under **Applications** or **Entra ID**, depending on the layout) and press
   **New registration**.
3. Fill it in:
   - **Name:** your launcher's name. Players see it on Microsoft's sign-in page.
   - **Supported account types:** **Personal Microsoft accounts only**. Minecraft accounts are personal accounts, and
     the launcher signs in through Microsoft's `consumers` endpoint. The default, "Single tenant only", does not work.
   - **Redirect URI:** platform **Public client/native (mobile & desktop)**, address `http://localhost`
   - **Service management reference:** leave it empty.
4. Press **Register** and copy the **Application (client) ID** from the page that opens. That is your Microsoft
   client ID.
5. Open **Authentication** and:
   - under **Mobile and desktop applications**, add a second redirect URI, `http://127.0.0.1`
   - set **Allow public client flows** to **Yes**: signing in with a code, in the launcher or on a website, needs it
   - press **Save**
6. Optional, under **Branding & properties**: a logo, your home page and your privacy statement.

A launcher is a desktop app, so it needs no client secret, certificate or Application ID URI. Its client ID is not a
secret either; it ends up in every copy of the program.

### Ask Mojang to allow it

Open <https://aka.ms/mce-reviewappid> and submit your Application (client) ID. Example text for where the form asks
what the app is and how it uses Minecraft's services; change the names and links to your own, and leave out what
your fork does not do:

> [Name] is a free, open-source (GPL-3.0) launcher for Minecraft: Java Edition on Windows, macOS and Linux, based on
> Portal Launcher. Website: [your site]. Source: [your repository].
>
> Players sign in with their own Microsoft account in their browser (authorization code flow with a localhost
> redirect, or the device code flow). The launcher then uses Xbox Live user authentication, XSTS for
> rp://api.minecraftservices.com/, and api.minecraftservices.com to check that the player owns Minecraft: Java Edition,
> read their profile and skin, and start the game with their own session. [If you run an account service: Our account
> service uses the same sign-in only to learn which Minecraft account a player is.] Tokens stay on the player's
> computer and are never stored or passed on by any server. The launcher does not sell or offer access to accounts,
> does not ask for passwords, and changes nothing on a player's account beyond what the official launcher does (for
> example, setting their skin or cape when they ask).

### Try it, then switch

1. When Mojang approves the app, paste its client ID into Settings > Network > Microsoft application ID in your own
   launcher, sign in, and start a game.
2. If that works, clear the field again and add the ID as the `PORTAL_MSA_CLIENT_ID` secret. Do not add the secret
   before Mojang approves the app: the next build would sign everyone in with an app Minecraft refuses.
3. Players who were signed in with a build that had another client ID sign in once more after updating; the launcher
   sees that the ID changed and asks them again.
4. If you also run Portal's account service (portal-api), set the same ID as its `MS_CLIENT_ID` (with
   `wrangler secret put MS_CLIENT_ID`, or in the worker's settings in the Cloudflare dashboard), so its website
   sign-in uses the same app.

## CurseForge

CurseForge (Overwolf) gives out keys after reviewing an application, and emails the key once it is approved.

1. Read the [3rd party API terms](https://support.curseforge.com/en/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions).
   The form asks you to accept them.
2. Fill in the application form linked from CurseForge's
   [API key article](https://support.curseforge.com/support/solutions/articles/9000208346), at
   <https://forms.monday.com/forms/dce5ccb7afda9a1c21dab1a1aa1d84eb?r=use1>.
3. When the key arrives, add it as `PORTAL_CURSEFORGE_API_KEY`. It starts with `$2a$10$`; paste all of it.

Example text for the project and how it uses the API; again, use your own names and links:

> **Project:** [Name], a free, open-source (GPL-3.0) Minecraft: Java Edition launcher for Windows, macOS and Linux,
> based on Portal Launcher. Website: [your site]. Source: [your repository].
>
> **How it uses the API:** players search and browse CurseForge modpacks, mods, resource packs, shaders and data
> packs inside the launcher, open project pages, and install and update them. Downloads use the file download URLs
> the API returns. Files whose authors have turned off third-party distribution are never downloaded by the launcher:
> the player is sent to the file's page on curseforge.com to download it there.
>
> **Server load:** requests come from players' own launchers, with one key built into each release. Each file is
> stored once on a player's disk however many of their instances use it, so it is not downloaded again for each
> instance.

The form may also ask how many users or requests to expect; give your own numbers.

## Imgur

The least urgent of the three: it only powers "Upload to Imgur" on the Screenshots page.

1. Sign in to Imgur and open <https://api.imgur.com/oauth2/addclient>.
2. Fill it in:
   - **Application name:** your launcher's name
   - **Authorization type:** **Anonymous usage without user authorization**. Uploads are anonymous, and the launcher
     never signs in to Imgur.
   - **Authorization callback URL:** leave it empty if the form allows it; otherwise your website
   - **Application website:** your website
   - **Email:** the address Imgur should write to
   - **Description:** for example, `Lets players of [Name], an open-source Minecraft launcher, upload their own game screenshots to Imgur anonymously.`
3. Copy the **Client ID** it shows (the client secret is not needed) and add it as `PORTAL_IMGUR_CLIENT_ID`. You can
   find it again at <https://imgur.com/account/settings/apps>.
