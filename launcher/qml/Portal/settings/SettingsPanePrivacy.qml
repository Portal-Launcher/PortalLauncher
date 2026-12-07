import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Sharing and privacy")
    intro: qsTr("What other people can see about you, and what leaves this PC.")

    // What others see right now, before the rows that change it.
    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Discord")
            display: false
            value: Settings.discordPresence ? qsTr("Shows what you play") : qsTr("Shows nothing")
        }
        SettingsFact {
            label: qsTr("Friends see")
            display: false
            value: Settings.showPlaying ? qsTr("What you play") : qsTr("Only that you are online")
        }
    }

    readonly property string examplePack: Library.count > 0 ? Library.all[0].name : qsTr("your pack")
    readonly property string docsUrl: {
        const hit = Settings.links.find(l => l.key === "docs")
        return hit ? hit.url : ""
    }

    SettingsGroup {
        title: qsTr("Discord")

        SettingsToggleRow {
            label: qsTr("Show on Discord that I am playing")
            description: qsTr("While a game is running, your Discord status names the instance, such as %1, and shows how long you have been in.").arg(pane.examplePack)
            keywords: "discord rich presence status activity"
            store: Settings
            settingKey: "discordPresence"
            switchName: "discordSwitch"

            notes: SettingsNote {
                visible: Settings.discordPresence && Settings.discordApplicationId.length === 0
                tone: "warning"
                text: qsTr("Nothing is shown until an application ID is filled in below.")
            }
        }

        SettingRow {
            id: discordIdRow
            label: qsTr("Discord application ID")
            description: qsTr("The number of the Discord application your status appears under. Make one on Discord's developer page and paste its ID here.")
            keywords: "discord application client id rich presence developer"
            store: Settings
            settingKey: "discordApplicationId"
            defaultText: qsTr("empty")
            dim: !Settings.discordPresence

            TextField {
                id: discordIdField
                objectName: "discordIdField"
                width: 210
                text: Settings.discordApplicationId
                placeholderText: qsTr("Application ID")
                validator: RegularExpressionValidator { regularExpression: /[0-9]{0,24}/ }
                Accessible.name: discordIdRow.label
                onEditingFinished: {
                    Settings.discordApplicationId = text
                    text = Qt.binding(() => Settings.discordApplicationId)
                }
            }
            Button {
                variant: "ghost"
                size: "sm"
                text: qsTr("Get one")
                trailingIconName: "arrow-up-right"
                tip: qsTr("Opens Discord's developer page in your browser")
                onClicked: App.openExternal("https://discord.com/developers/applications")
            }
        }

        SettingsChoiceRow {
            label: qsTr("What Discord shows")
            description: Settings.discordDetail === "pack" ? qsTr("The name of the instance, such as %1.").arg(pane.examplePack) : qsTr("Only that you are playing Minecraft, nothing about which pack.")
            keywords: "discord presence pack name hide"
            present: Settings.has.discordDetail === true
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
        caption: Accounts.modrinthSignedIn ? qsTr("Applies to the people on your Modrinth friends list.") : qsTr("This applies once you sign in to Modrinth under Accounts.")


        SettingsToggleRow {
            label: qsTr("When I am online")
            description: qsTr("Friends see a green dot by your name while Portal is open.")
            keywords: "friends online status presence visible invisible"
            present: Settings.has.showOnline === true
            store: Settings
            settingKey: "showOnline"
        }

        SettingsToggleRow {
            label: qsTr("What I am playing")
            description: qsTr("Friends see the name of the instance you are playing. Off, they only see that you are online.")
            keywords: "friends playing activity join pack online status presence"
            store: Settings
            settingKey: "showPlaying"
            dim: !Settings.showOnline
        }

        SettingsToggleRow {
            label: qsTr("My library")
            description: qsTr("Friends can see the names of your instances and ask for a copy. Your worlds and files are never shown.")
            keywords: "friends library instances list browse"
            present: Settings.has.showLibrary === true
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
                visible: pane.docsUrl.length > 0
                variant: "ghost"
                size: "sm"
                text: qsTr("Details")
                trailingIconName: "arrow-up-right"
                tip: qsTr("Opens the documentation in your browser")
                onClicked: App.openExternal(pane.docsUrl)
            }
        }
    }
}
