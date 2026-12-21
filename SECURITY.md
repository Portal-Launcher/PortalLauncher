# Security policy

Portal Launcher signs players in to their Minecraft accounts and talks to Portal's own service, so security problems matter a lot here. Thank you for taking the time to report one.

## How to report a problem

Please **don't open a public issue** for a security problem. Tell me privately in either of these ways:

- **On GitHub:** open the repository's [Security tab](https://github.com/Portal-Launcher/PortalLauncher/security) and press **Report a vulnerability**. Only you and I can see the report, and we can talk it through there.
- **By email:** write to **help@tinsley.dev** with "Security" in the subject.

It helps to include:

- what the problem is and what someone could do with it
- the Portal version (in Portal: Settings > About > Copy details) and your operating system
- the steps to show it happening, or a small proof of concept
- whether you have told anyone else

I'll reply to say I've got it, keep you posted while it's fixed, and credit you in the release notes if you'd like that.

## What is covered

- The Portal Launcher app and its installers, from the [latest release](https://github.com/Portal-Launcher/PortalLauncher/releases/latest)
- Portal's update files (`portal-latest.txt`, `portal-files.json` and their signature)
- Portal's account service at `api.portallauncher.com`
- The website at [portallauncher.com](https://portallauncher.com)

Only the latest release gets security fixes. Portal updates itself, so the fix reaches players through the normal update.

## What is not covered

- Problems in Minecraft itself, in mods or modpacks, or on Modrinth or CurseForge: please report those to their makers.
- Problems that also happen in Prism Launcher, which Portal is built on: please report those to the [Prism Launcher project](https://github.com/PrismLauncher/PrismLauncher/security) as well, so every launcher built on it gets the fix.
- A copy of Portal that you didn't download from this repository or portallauncher.com.

## Please don't

- access, change or delete other players' accounts or data
- run tests that slow down or take down `api.portallauncher.com` for other players
- share the problem publicly before a fix is out
