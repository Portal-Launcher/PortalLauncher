# Other launchers' icons

The icons of the launchers setup can import from, 256 by 256, named by the launcher ids that
`OnboardingImport.cpp` uses (`tintFor`). Every PNG under `qml/Portal` is built into the app, so a
QML file in `onboarding/` reaches one as `"../images/launchers/" + launcherId + ".png"`.

Nothing uses them yet. The import list shows the icon it reads from each launcher's program on
the PC, and a folder tile when it finds no program; these are there for when that tile should be
the launcher's own icon instead.

| File | Where it came from |
|---|---|
| `prism.png` | Prism Launcher's Windows icon, `program_info/prismlauncher.ico` in this repository's history (before the rebrand) |
| `multimc.png` | MultiMC's Windows icon, `branding/MultiMC.ico` in github.com/MultiMC/Launcher |
| `mojang.png` | The Minecraft Launcher's icon, read from Mojang's own installer (`MinecraftInstaller.exe` from launcher.mojang.com) |
| `modrinth.png` | Modrinth's logo, `launcher/resources/multimc/scalable/instances/modrinth.svg` in this repository. Not read from the Modrinth App itself. |

Each icon belongs to its own project and is shown only to name that launcher.
