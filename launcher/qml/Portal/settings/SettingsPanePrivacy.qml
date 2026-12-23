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
            value: !Settings.discordPresence ? qsTr("Shows nothing") : Settings.discordDetail === "minecraft" ? qsTr("Shows only Minecraft") : qsTr("Shows what you play")
        }
        SettingsFact {
            label: qsTr("Friends see")
            display: false
            // The same words as the Portal account pane, from the same switches.
            value: Together.signedIn && Together.prefs.presence === "nobody" ? qsTr("Nothing") : Settings.showPlaying ? qsTr("What you play") : qsTr("Only that you are online")
        }
    }

    // The example of the Discord card, and how the connection stands.
    readonly property var discord: Settings.discord
    // The switches of the card: one plain value each.
    readonly property var more: SettingsUi.more
    // Nothing the switches below say is sent.
    readonly property bool cardClosed: !Settings.discordPresence || Settings.discordDetail === "minecraft"
    // Portal's help article on everything it sends and to whom.
    readonly property string docsUrl: App.helpUrl("what-is-sent")

    SettingsGroup {
        title: qsTr("Discord")

        SettingsToggleRow {
            label: qsTr("Show on Discord that I am playing")
            answers: qsTr("discord status; rich presence; show what i play on discord")
            description: qsTr("Friends on Discord see which instance you are playing and for how long. Portal tells the Discord app on this PC, and nothing ever appears over your game.")
            keywords: "discord rich presence status activity"
            store: Settings
            settingKey: "discordPresence"
            switchName: "discordSwitch"

            notes: SettingsNote {
                readonly property string status: Settings.discordPresence ? pane.discord.status : "off"

                visible: text.length > 0
                tone: status === "noId" ? "warning" : status === "refused" ? "danger" : status === "live" ? "good" : "plain"
                text: status === "noId" ? qsTr("Nothing is shown until an application ID is filled in below. It is a number of 17 to 20 digits.")
                    : status === "refused" ? qsTr("Discord does not know this application ID. Check the number below.")
                    : status === "waiting" ? qsTr("Looking for the Discord app. Your status appears by itself once it is open.")
                    : status === "live" ? qsTr("Connected to Discord.") : ""
            }
        }

        SettingRow {
            id: previewRow
            label: qsTr("How it looks")
            description: qsTr("An example with the game you played last, drawn the way the real one is put together. A button on it is seen by your friends only: Discord leaves it out of your own view.")
            keywords: "preview example card discord status idle away"
            dim: !Settings.discordPresence

            Segmented {
                objectName: "discordScene"
                options: [
                    { value: "game", label: qsTr("Playing") },
                    { value: "launcher", label: qsTr("In Portal") },
                    { value: "away", label: qsTr("Away") }
                ]
                value: pane.discord.scene
                onPicked: v => {
                    value = Qt.binding(() => pane.discord.scene)
                    pane.discord.scene = v
                }
            }

            below: SettingsDiscordCard {
                objectName: "discordCard"
                width: parent.width
                card: pane.discord.card
                application: pane.discord.portalApplication ? "Portal Launcher" : qsTr("Your application's name")
                opacity: Settings.discordPresence ? 1 : 0.5
            }
        }

        SettingsChoiceRow {
            label: qsTr("How much to tell")
            description: qsTr("Just Minecraft says that you are playing it and leaves out everything about which instance: no name, no picture, no link and none of your own words.")
            keywords: "discord privacy private anonymous hide name streamer"
            store: Settings
            settingKey: "discordDetail"
            choiceName: "discordDetail"
            dim: !Settings.discordPresence
            options: [
                { value: "pack", label: qsTr("What is switched on below") },
                { value: "minecraft", label: qsTr("Just Minecraft") }
            ]
        }

        SettingRow {
            id: discordIdRow
            label: qsTr("Discord application ID")
            description: pane.discord.builtInId
                ? qsTr("Your status appears under Portal's own application. Fill in the ID of one you made to use its name instead; Portal's logo is left out then.")
                : qsTr("The number of the Discord application your status appears under. Make one on Discord's developer page and paste its ID here.")
            keywords: "discord application client id rich presence developer"
            store: Settings
            settingKey: "discordApplicationId"
            defaultText: qsTr("empty")
            dim: !Settings.discordPresence
            // Nobody needs it while Portal brings its own.
            advanced: pane.discord.builtInId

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
    }

    SettingsGroup {
        title: qsTr("On the Discord card")
        caption: Settings.discordDetail === "minecraft" ? qsTr("Waits while only Minecraft is told.") : qsTr("The example above changes along. One instance can be kept out of it in its own Settings tab.")

        SettingsToggleRow {
            label: qsTr("Name of the instance")
            description: qsTr("The first line, and what a member list says you are playing. Off, both say Minecraft.")
            keywords: "discord pack title name hide"
            store: pane.more
            settingKey: "discordName"
            dim: pane.cardClosed

            notes: SettingsNote {
                visible: !pane.cardClosed && pane.more.discordName === false && (pane.more.discordIcon === true || pane.more.discordButton === true)
                text: qsTr("The picture and the button still give away which modpack it is.")
            }
        }
        SettingsToggleRow {
            label: qsTr("Picture of the modpack")
            description: pane.discord.portalApplication
                ? qsTr("The square logo it has on Modrinth or CurseForge. Other instances show Portal's logo.")
                : qsTr("The square logo it has on Modrinth or CurseForge. Other instances go without a picture.")
            keywords: "discord icon image art logo"
            store: pane.more
            settingKey: "discordIcon"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Version of Minecraft")
            description: qsTr("Left out where the name of the instance says it already.")
            keywords: "discord game version number"
            store: pane.more
            settingKey: "discordVersion"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Mod loader")
            description: qsTr("Fabric, Quilt, Forge or NeoForge. Minecraft without one says nothing here.")
            keywords: "discord fabric quilt forge neoforge"
            store: pane.more
            settingKey: "discordLoader"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Time since the game started")
            description: qsTr("Discord counts it up by itself.")
            keywords: "discord elapsed timer session how long"
            store: pane.more
            settingKey: "discordElapsed"
            dim: !Settings.discordPresence
        }
        SettingsToggleRow {
            label: qsTr("Hours played so far")
            description: qsTr("All the hours in this instance before today's game, once there is at least one.")
            keywords: "discord total hours"
            store: pane.more
            settingKey: "discordPlayed"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Button to the modpack's page")
            description: qsTr("Friends can open the pack on Modrinth or CurseForge. Only for instances made from a pack there.")
            keywords: "discord link website view on modrinth"
            store: pane.more
            settingKey: "discordButton"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Button to get Portal")
            description: qsTr("Friends who don't have Portal yet can get it from your card. It opens portallauncher.com.")
            keywords: "discord get portal launcher download website invite friends button"
            store: pane.more
            settingKey: "discordGetPortal"
            dim: pane.cardClosed
        }
        SettingsToggleRow {
            label: qsTr("Also while no game runs")
            description: qsTr("Says that you are choosing what to play, and Idle once another program has been in front for five minutes.")
            keywords: "discord launcher open idle away browsing"
            store: pane.more
            settingKey: "discordLauncher"
            dim: !Settings.discordPresence
        }
        SettingsTextRow {
            label: qsTr("First line in your words")
            description: qsTr("Empty, Portal writes it. These fill themselves in: {name}, {version}, {loader} and {playtime}.")
            keywords: "discord custom text template details"
            store: pane.more
            settingKey: "discordLine1"
            fieldName: "discordLine1"
            placeholder: pane.discord.plainLine1
            dim: pane.cardClosed
        }
        SettingsTextRow {
            label: qsTr("Second line in your words")
            description: qsTr("The same for the line under it. A part that is switched off above stays out here too.")
            keywords: "discord custom text template state"
            store: pane.more
            settingKey: "discordLine2"
            fieldName: "discordLine2"
            placeholder: pane.discord.plainLine2
            dim: pane.cardClosed
        }
    }

    SettingsGroup {
        title: qsTr("What friends can see")
        caption: Together.signedIn && Accounts.modrinthSignedIn ? qsTr("Applies to your friends on Portal and on Modrinth.")
               : Together.signedIn ? qsTr("Applies to your friends on Portal.")
               : Accounts.modrinthSignedIn ? qsTr("Applies to the people on your Modrinth friends list.")
               : qsTr("This applies once you have friends: on Portal with your Minecraft account, or on Modrinth.")


        SettingsToggleRow {
            label: qsTr("What I am playing")
            description: qsTr("Friends see the name of the instance you are playing. Off, they only see that you are online.")
            keywords: "friends playing activity join pack online status presence"
            store: Settings
            settingKey: "showPlaying"
            dim: !Settings.showOnline
        }

        SettingsToggleRow {
            visible: Together.available
            label: qsTr("Friends can follow me to servers")
            description: qsTr("Your friends on Portal see the name of the public server you are on, and Join takes them there. A server without a public name, a Realm and a server you keep private are never shown.")
            keywords: "friends server address follow join multiplayer public"
            store: Settings
            settingKey: "followServers"
            dim: !Settings.showOnline || !Settings.showPlaying
        }

        SettingsToggleRow {
            visible: Together.available && Together.canJoinWorlds
            label: qsTr("Which mods my world runs")
            description: qsTr("Only for a friend you let into your world: their Portal compares its mods with theirs and can get the missing ones. It sees each mod's file name and version, and which version of the pack it is. Off, they have to find out what is missing themselves.")
            keywords: "friends world join mods list file names compare same share missing"
            store: Settings
            settingKey: "tellWorldMods"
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
            // The program that does it comes with Portal for Windows only.
            present: Settings.has.shrinkPacks !== false // only on windows
        }
    }

    SettingsGroup {
        title: qsTr("What leaves this PC")

        SettingRow {
            // With a Portal account the play statistics are on until they are turned off (Settings, Account).
            readonly property bool account: Together.available && Together.enabled && Together.signedIn
            readonly property bool counting: account && Together.prefs.stats !== false
            // Asked for on its own, and off until it is answered with a yes.
            readonly property bool helping: account && Together.helpAnswer === "yes"
            readonly property string help: helping ? " " + (Together.namesAnswer === "yes"
                ? qsTr("You help make Portal better, so it also sends which Portal features you use, what kind of PC you have with the names of its processor and graphics card, and how games start and crash.")
                : qsTr("You help make Portal better, so it also sends which Portal features you use, what kind of PC you have, and how games start and crash.")) : ""
            label: counting ? qsTr("Your play statistics are kept with your Portal account") : helping ? qsTr("You help make Portal better") : qsTr("Portal collects no usage statistics")
            description: counting
                ? qsTr("It talks to Microsoft to sign you in, to Modrinth and CurseForge to find and download content, and to Discord only while the switch above is on. Your Portal account keeps your Minecraft name, your friends, and whether you are online and what you play. It also keeps your play statistics: your sessions, packs and mods, and the counts Minecraft keeps in your worlds and on servers. You and Portal's admin can see them. You can turn them off or remove them in Settings, under Account.") + help
                : account
                ? qsTr("It talks to Microsoft to sign you in, to Modrinth and CurseForge to find and download content, and to Discord only while the switch above is on. Your Portal account keeps your Minecraft name, your friends, and whether you are online and what you play, for as long as the account is on. Your play statistics are off, so what you play is not recorded.") + help
                : qsTr("It talks to Microsoft to sign you in, to Modrinth and CurseForge to find and download content, and to Discord only while the switch above is on.")
            keywords: "privacy telemetry analytics data tracking statistics"
            iconName: "shield-check"

            Button {
                visible: pane.docsUrl.length > 0
                variant: "ghost"
                size: "sm"
                text: qsTr("Details")
                trailingIconName: "arrow-up-right"
                tip: qsTr("What Portal sends, and to whom, in Portal's help")
                onClicked: App.openExternal(pane.docsUrl)
            }
        }
    }
}
