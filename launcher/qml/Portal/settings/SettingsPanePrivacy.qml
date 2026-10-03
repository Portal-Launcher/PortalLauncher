import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Sharing and privacy")
    intro: qsTr("What other people can see about you, and what leaves this PC.")
    legacyPage: "proxy"
    legacyLabel: qsTr("Proxy and network")

    readonly property string examplePack: Library.count > 0 ? Library.all[0].name : qsTr("your pack")

    SettingsGroup {
        title: qsTr("Discord")

        SettingsToggleRow {
            label: qsTr("Show on Discord that I am playing")
            description: qsTr("While a game is running, your Discord status says so and shows how long you have been in.")
            keywords: "discord rich presence status activity"
            store: Settings
            settingKey: "discordPresence"
            switchName: "discordSwitch"
        }

        SettingsChoiceRow {
            label: qsTr("What Discord shows")
            description: Settings.discordDetail === "pack" ? qsTr("The name of the instance, such as %1.").arg(pane.examplePack) : qsTr("Only that you are playing Minecraft, nothing about which pack.")
            keywords: "discord presence pack name hide"
            store: Settings
            settingKey: "discordDetail"
            dim: !Settings.discordPresence
            options: [
                { value: "pack", label: qsTr("The pack name") },
                { value: "game", label: qsTr("Just Minecraft") }
            ]
        }
    }

    SettingsGroup {
        title: qsTr("What friends can see")
        caption: Friends.signedIn ? qsTr("Applies to the people on your Modrinth friends list.") : qsTr("These apply once you sign in to Modrinth under Accounts.")

        SettingsToggleRow {
            label: qsTr("When I am online")
            description: qsTr("Friends see a green dot by your name while Portal is open.")
            keywords: "friends online status presence visible invisible"
            store: Settings
            settingKey: "showOnline"
        }

        SettingsToggleRow {
            label: qsTr("What I am playing")
            description: Settings.showOnline ? qsTr("Friends see the pack you are in, and can ask to join you.") : qsTr("Friends cannot see this while you appear offline.")
            keywords: "friends playing activity join pack"
            store: Settings
            settingKey: "showPlaying"
            dim: !Settings.showOnline
        }

        SettingsToggleRow {
            label: qsTr("My library")
            description: qsTr("Friends can see the names of your instances and ask for a copy. Your worlds and files are never shown.")
            keywords: "friends library instances list browse"
            store: Settings
            settingKey: "showLibrary"
        }
    }

    SettingsGroup {
        title: qsTr("Sharing packs")

        SettingsToggleRow {
            label: qsTr("Shrink resource packs before sharing")
            description: qsTr("Portal compresses the textures and sounds in a copy of each resource pack, so friends download less. Your own files stay exactly as they are.")
            keywords: "optimize optimise resource packs compress packsquash share upload size"
            store: Settings
            settingKey: "optimizeResourcePacks"
        }
    }

    SettingsGroup {
        title: qsTr("What leaves this PC")

        SettingRow {
            label: qsTr("Portal does not collect usage statistics")
            description: qsTr("It talks to Microsoft to sign you in, to Modrinth and CurseForge to find and download content, and to Discord only while the switch above is on.")
            keywords: "privacy telemetry analytics data tracking statistics"
            iconName: "shield-check"

            Button {
                variant: "ghost"
                size: "sm"
                text: qsTr("Details")
                trailingIconName: "arrow-up-right"
                tip: qsTr("Opens the documentation in your browser")
                onClicked: App.openExternal("https://portallauncher.com/docs")
            }
        }
    }
}
