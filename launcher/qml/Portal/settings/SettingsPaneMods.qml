import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Mods and packs")
    intro: qsTr("How Portal installs and updates mods and modpacks, and what it does with a mod you have to fetch yourself.")

    readonly property var more: SettingsUi.more

    SettingsGroup {
        title: qsTr("Modpacks")

        SettingsToggleRow {
            label: qsTr("Look for modpack updates")
            description: qsTr("Check Modrinth and CurseForge for newer modpack versions. Open an instance and choose Pack versions to see available versions and updates.")
            keywords: "modpack pack update check new version modrinth curseforge"
            store: pane.more
            settingKey: "checkPackUpdates"
        }

        SettingsToggleRow {
            label: qsTr("Offer to update a pack I already have")
            description: qsTr("When you install a modpack that is already in your library, Portal offers to update that instance instead of making a second one.")
            keywords: "modpack pack update existing instance duplicate prompt ask"
            store: pane.more
            settingKey: "askPackUpdates"
        }

        SettingsToggleRow {
            label: qsTr("Download game files when an instance is made")
            description: qsTr("When off, a new instance is created right away and Minecraft's own files are downloaded the first time you press Play.")
            keywords: "download game files create instance assets libraries first launch"
            store: pane.more
            settingKey: "fetchGameFilesOnCreate"
        }
    }

    SettingsGroup {
        title: qsTr("Mods")

        SettingsChoiceRow {
            label: qsTr("Mod updates to offer")
            description: pane.more === null ? "" : pane.more.modUpdateTypes === "release" ? qsTr("Only finished releases of a mod count as an update.")
                       : pane.more.modUpdateTypes === "beta" ? qsTr("Beta versions count as updates too. They come out sooner but may have more bugs.")
                       : qsTr("Every version a mod author publishes counts, alpha builds included.")
            keywords: "mod update release beta alpha channel versions"
            store: pane.more
            settingKey: "modUpdateTypes"
            choiceName: "modUpdateTypes"
            options: [
                { value: "release", label: qsTr("Releases") },
                { value: "beta", label: qsTr("And betas") },
                { value: "all", label: qsTr("Everything") }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Look for mod updates when Portal starts")
            description: qsTr("Shortly after Portal opens, it checks Modrinth and CurseForge for updates to every instance's mods. The number of updates shows in the library, in notifications and on each instance.")
            keywords: "mod update check startup start automatic look"
            store: pane.more
            settingKey: "modUpdatesOnStart"
        }

        SettingsChoiceRow {
            label: qsTr("Look for mod updates again")
            description: pane.more === null ? "" : pane.more.modUpdatesEvery === "never" ? qsTr("Only when Portal starts or when you press Check now.")
                       : pane.more.modUpdatesEvery === "hourly" ? qsTr("Every hour while Portal is open.")
                       : pane.more.modUpdatesEvery === "daily" ? qsTr("Once a day while Portal is open.")
                       : qsTr("Every six hours while Portal is open.")
            keywords: "mod update check interval hours often schedule automatic"
            store: pane.more
            settingKey: "modUpdatesEvery"
            choiceName: "modUpdatesEvery"
            options: [
                { value: "never", label: qsTr("Never") },
                { value: "hourly", label: qsTr("Hourly") },
                { value: "often", label: qsTr("Every 6 hours") },
                { value: "daily", label: qsTr("Daily") }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Install what a mod needs")
            description: qsTr("When a mod depends on other mods or libraries, Portal finds them, installs them and keeps them updated along with it.")
            keywords: "dependencies dependency required library automatic"
            store: pane.more
            settingKey: "modDependencies"
        }

        SettingsToggleRow {
            label: qsTr("Remember where mods came from")
            description: qsTr("Portal saves which site and version each mod came from. Updates, version changes and health checks need this.")
            keywords: "metadata index packwiz toml mod tracking"
            store: pane.more
            settingKey: "modMetadata"

            notes: SettingsNote {
                visible: pane.more !== null && pane.more.modMetadata === false
                tone: "warning"
                text: qsTr("Without this, Portal can't offer mod updates or tell which version a mod is.")
            }
        }
    }

    SettingsGroup {
        title: qsTr("Mods you download by hand")
        caption: qsTr("Some authors do not let launchers download their mods. Portal then asks you to fetch the file in your browser and picks it up from there.")

        SettingsToggleRow {
            label: qsTr("Look for them on Modrinth first")
            description: qsTr("Portal looks for the same file on Modrinth before it asks you to fetch it by hand.")
            keywords: "blocked mods curseforge modrinth fallback third party download"
            store: pane.more
            settingKey: "blockedModsFallback"
        }

        SettingsTextRow {
            label: qsTr("Browser downloads")
            description: qsTr("Where your browser saves files. Portal watches this folder while it waits for a mod and picks the file up.")
            keywords: "folder path downloads browser blocked mods curseforge watch directory"
            store: pane.more
            settingKey: "downloadsDir"
            browse: "folder"
            mono: true
            fieldWidth: 330
        }

        SettingsToggleRow {
            label: qsTr("Look in its subfolders too")
            description: qsTr("For browsers that sort downloads into folders of their own.")
            keywords: "downloads subfolders recursive blocked mods"
            store: pane.more
            settingKey: "downloadsRecursive"
        }

        SettingsToggleRow {
            label: qsTr("Move picked-up files instead of copying them")
            description: qsTr("The file leaves the downloads folder once it is in the instance.")
            keywords: "downloads move copy blocked mods"
            store: pane.more
            settingKey: "moveBlockedMods"
        }
    }
}
