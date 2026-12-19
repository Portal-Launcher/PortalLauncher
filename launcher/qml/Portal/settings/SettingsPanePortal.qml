import QtQuick
import Portal
import Portal.Backend

// Your Portal account: the Minecraft account you play on, known to Portal so
// friends can find you by name and your things follow you to another PC.
SettingsSection {
    id: pane

    title: qsTr("Portal account")
    intro: qsTr("Friends by Minecraft name, playing in each other's worlds, and what follows you to another PC. You are signed in with the Minecraft account you play on; there is no second account and no password.")

    readonly property string state: Together.state
    readonly property bool on: Together.signedIn
    readonly property var modrinth: Together.modrinth
    readonly property bool modrinthLinked: String(modrinth.name || "").length > 0

    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Signed in as")
            display: false
            value: pane.on ? Together.name : pane.state === "connecting" ? qsTr("Signing in") : qsTr("Nobody")
        }
        SettingsFact {
            label: qsTr("Friends see")
            display: false
            value: !pane.on ? qsTr("Nothing") : Together.prefs.presence === "nobody" ? qsTr("Nothing") : Settings.showPlaying ? qsTr("What you play") : qsTr("Only that you are online")
        }
        SettingsFact {
            label: qsTr("Your world")
            display: false
            value: !pane.on || Together.audience === "off" ? qsTr("Closed") : Together.audience === "friends" ? qsTr("Open to friends") : qsTr("Friends can ask")
        }
    }

    Dialog {
        id: deleteDialog

        title: qsTr("Delete your Portal account?")
        subtitle: qsTr("Your friends list, what you saved to the account and your statistics are removed from Portal for good. Nothing is removed from this PC, and your Minecraft account is untouched. Type %1 to confirm.").arg(Together.name)
        onOpened: {
            typed.text = ""
            typed.forceActiveFocus()
        }

        TextField {
            id: typed
            objectName: "deleteAccountName"
            width: parent ? parent.width : 0
            placeholderText: Together.name
            maximumLength: 16
        }
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: deleteDialog.close()
            },
            Button {
                objectName: "deleteAccountConfirm"
                variant: "danger"
                iconName: "trash-2"
                text: qsTr("Delete for good")
                enabled: typed.text.trim().toLowerCase() === Together.name.toLowerCase() && Together.name.length > 0
                onClicked: {
                    Together.deleteAccount(typed.text)
                    deleteDialog.close()
                }
            }
        ]
    }

    SettingsGroup {
        title: qsTr("Account")

        SettingsToggleRow {
            label: qsTr("Use a Portal account")
            answers: qsTr("portal account; sign in; friends; turn off account; log out of portal")
            description: qsTr("Portal checks with Minecraft's own services that the account is yours. Your Microsoft sign-in stays on this PC; Portal never sees it. Off, nothing about you is sent and friends see you as gone.")
            keywords: "portal account sign in out online friends service cloud"
            switchName: "portalAccountSwitch"
            checked: Together.enabled
            onFlipped: on => Together.enabled = on

            notes: SettingsNote {
                visible: text.length > 0
                busy: pane.state === "connecting"
                tone: pane.state === "failed" ? "warning" : pane.state === "signedIn" ? "good" : "plain"
                text: !Together.available ? qsTr("This build of Portal has no account service built in.")
                    : pane.state === "noAccount" ? qsTr("Add a Minecraft account first, under Accounts.")
                    : pane.state === "connecting" ? qsTr("Signing in.")
                    : pane.state === "failed" ? (Together.problem.length > 0 ? Together.problem : qsTr("Portal could not be reached."))
                    : pane.state === "signedIn" ? (Together.online ? qsTr("Signed in as %1.").arg(Together.name) : qsTr("Signed in as %1. The live line is reconnecting.").arg(Together.name))
                    : ""
                actionText: pane.state === "failed" ? qsTr("Try again") : ""
                onTriggered: Together.retry()
            }
        }

        SettingRow {
            label: qsTr("Your account on the website")
            description: qsTr("See what Portal keeps about you, download all of it, and manage it away from this PC. Opens signed in, without a password.")
            keywords: "website web account export download data portallauncher.com"
            dim: !pane.on

            Button {
                objectName: "portalWebsite"
                enabled: pane.on
                iconName: "external-link"
                text: qsTr("Open")
                onClicked: Together.openWebsite()
            }
        }

        SettingRow {
            label: qsTr("Other PCs")
            description: qsTr("Signs your Portal account out on every other PC and browser. They sign in again by themselves the next time Portal opens there with your Minecraft account.")
            keywords: "sign out everywhere devices sessions other computers"
            dim: !pane.on

            Button {
                objectName: "portalSignOutOthers"
                enabled: pane.on
                iconName: "log-out"
                text: qsTr("Sign out elsewhere")
                onClicked: Together.signOutOthers()
            }
        }
    }

    SettingsGroup {
        title: qsTr("On your other PCs")

        SettingsToggleRow {
            label: qsTr("Keep my launcher settings with my account")
            answers: qsTr("sync settings between computers; new pc; restore my settings; cloud settings")
            description: qsTr("The settings that are about you travel with the account: language, theme and accent, how the library looks, what friends and Discord see. Sign in on another PC and they are there. Folders, memory, Java and window size stay with each PC. When two PCs change different settings, both changes are kept.")
            keywords: "sync cloud settings another pc computer new restore backup account follow"
            switchName: "portalKeepSettings"
            dim: !pane.on
            checked: Together.keepSettings
            onFlipped: on => Together.keepSettings = on
        }
    }

    SettingsGroup {
        title: qsTr("Friends")

        SettingsChoiceRow {
            label: qsTr("Who can send you friend requests")
            description: qsTr("Nobody hides you from being added. People who try are not told why nothing arrives.")
            keywords: "friend requests privacy who can add me strangers"
            choiceName: "portalRequests"
            dim: !pane.on
            options: [
                { value: "everyone", label: qsTr("Everyone") },
                { value: "nobody", label: qsTr("Nobody") }
            ]
            value: Together.prefs.requests || "everyone"
            onPicked: v => Together.setPref("requests", v)
        }

        SettingsToggleRow {
            label: qsTr("Let friends see when I am online")
            answers: qsTr("appear offline; invisible; hide online status from friends")
            description: qsTr("Friends see that you are online, away, or playing. Off, you look offline to everyone and nobody can ask to join your world. What is shown about the game itself is under Sharing and privacy.")
            keywords: "presence online status invisible appear offline hide"
            switchName: "portalPresence"
            dim: !pane.on
            checked: Together.prefs.presence !== "nobody"
            onFlipped: on => Together.setPref("presence", on ? "friends" : "nobody")
        }

        SettingRow {
            label: qsTr("Friends you have in Minecraft")
            description: qsTr("Minecraft has its own friends list since 26.2. This sends each of them a Portal friend request, once, for the account you play on now. Nothing changes in Minecraft, and Portal does not keep looking at that list.")
            keywords: "minecraft friends list import bring over mojang microsoft"
            dim: !pane.on

            Button {
                objectName: "portalBringMinecraft"
                enabled: pane.on && Together.bringing.length === 0
                busy: Together.bringing === "minecraft"
                iconName: "user-plus"
                text: qsTr("Send requests")
                onClicked: Together.bringMinecraftFriends()
            }
        }

        SettingRow {
            label: qsTr("Modrinth")
            description: pane.modrinthLinked
                ? qsTr("Connected as %1. Shared packs are kept on Modrinth; on a new PC Portal signs you in there again by itself. Portal looked at your Modrinth friends once, when you connected, and does not look again.").arg(pane.modrinth.name)
                : qsTr("Optional. Shared packs are kept on Modrinth, so sharing needs it. Connecting also looks at your Modrinth friends once: the ones who connect theirs too become friends here.")
            keywords: "modrinth connect link friends import shared packs"
            dim: !pane.on

            Button {
                objectName: "portalModrinth"
                enabled: pane.on && Together.bringing.length === 0
                busy: Together.bringing === "modrinth"
                iconName: pane.modrinthLinked ? "unlink" : "link"
                text: pane.modrinthLinked ? qsTr("Disconnect") : qsTr("Connect")
                onClicked: pane.modrinthLinked ? Together.disconnectModrinth() : Together.connectModrinth()
            }

            below: Column {
                visible: Together.waitingFor.length > 0
                width: parent ? parent.width : 0
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("Modrinth friends who have not connected theirs yet. Taking one off this list changes nothing on Modrinth.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    bottomPadding: 6
                }
                Repeater {
                    model: Together.waitingFor

                    Item {
                        id: waiting
                        required property var modelData

                        width: parent.width
                        height: 34

                        Label {
                            width: parent.width - forget.width - 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: waiting.modelData.name
                        }
                        Button {
                            id: forget
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove %1 from the waiting list").arg(waiting.modelData.name)
                            onClicked: Together.forgetWaiting(waiting.modelData.provider, waiting.modelData.remote)
                        }
                    }
                }
            }
        }

        SettingRow {
            present: Together.blocked.length > 0
            label: qsTr("Blocked players")
            description: qsTr("They cannot send you requests, see when you are online or ask to join your world. They are not told.")
            keywords: "blocked block list unblock"

            below: Column {
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: Together.blocked

                    Item {
                        id: blockedRow
                        required property var modelData

                        width: parent.width
                        height: 34

                        Label {
                            width: parent.width - unblock.width - 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: blockedRow.modelData.name
                        }
                        Button {
                            id: unblock
                            objectName: "unblock-" + blockedRow.modelData.userId
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Unblock")
                            Accessible.name: qsTr("Unblock %1").arg(blockedRow.modelData.name)
                            onClicked: Together.unblock(blockedRow.modelData.userId)
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Your world")

        SettingsChoiceRow {
            label: qsTr("Who can join the world you are playing")
            answers: qsTr("let friends join my singleplayer world; stop friends joining; world hosting; open to lan")
            description: Together.audience === "off" ? qsTr("Nobody. Friends see what you play and nothing about joining.")
                       : Together.audience === "friends" ? qsTr("Friends come in without asking. The world opens for the first one who does, and only they can reach it.")
                       : qsTr("Friends can ask, and you answer each time in Portal. Until you let someone in, the world is not open at all.")
            keywords: "world hosting join singleplayer friends ask lan open private"
            choiceName: "portalWorldAudience"
            dim: !pane.on
            options: [
                { value: "off", label: qsTr("Nobody") },
                { value: "ask", label: qsTr("Ask me") },
                { value: "friends", label: qsTr("Friends") }
            ]
            value: Together.audience
            onPicked: v => Together.audience = v

            notes: SettingsNote {
                visible: Together.audience !== "off"
                text: qsTr("A friend who joins connects straight to this PC, so the two of you can see each other's internet address. Minecraft still checks that they own the game. A world with a friend in it no longer pauses when you open the menu.")
            }
        }
    }

    SettingsGroup {
        title: qsTr("Your year in Minecraft")

        SettingsToggleRow {
            label: qsTr("Keep my play statistics")
            answers: qsTr("wrapped; year in review; track playtime; statistics; how long did i play")
            description: qsTr("Off unless you switch it on. On, Portal keeps each session with your account: when, how long, which pack, version and loader, and whether it crashed. After a session it also takes the numbers Minecraft itself counts in the worlds you played, such as blocks mined, distance walked and mobs defeated. World names, seeds, coordinates and chat are never sent. Only you can see them, on the website.")
            keywords: "statistics stats wrapped year review playtime tracking hours sessions analytics opt in"
            switchName: "portalStats"
            dim: !pane.on
            checked: Together.prefs.stats === true
            onFlipped: on => Together.setPref("stats", on)

            notes: SettingsNote {
                visible: pane.on && Together.prefs.stats === true
                text: qsTr("Sessions played without a connection wait on this PC and are sent with the next one.")
                actionText: qsTr("See my year")
                actionIcon: "external-link"
                onTriggered: Together.openWebsite()
            }
        }

        SettingRow {
            label: qsTr("Remove my statistics")
            description: qsTr("Deletes every session and every world count kept with your account. The switch above decides whether new ones are kept.")
            keywords: "delete statistics remove stats erase history"
            dim: !pane.on

            Button {
                objectName: "portalForgetStats"
                enabled: pane.on
                iconName: "trash-2"
                text: qsTr("Remove")
                onClicked: forgetDialog.open()
            }
        }
    }

    Dialog {
        id: forgetDialog

        title: qsTr("Remove your play statistics?")
        subtitle: qsTr("Every session and world count kept with your account is deleted for good. Your worlds and the play time Portal shows on this PC stay.")
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: forgetDialog.close()
            },
            Button {
                objectName: "portalForgetStatsConfirm"
                variant: "danger"
                iconName: "trash-2"
                text: qsTr("Remove")
                onClicked: {
                    Together.forgetStats()
                    forgetDialog.close()
                }
            }
        ]
    }

    SettingsGroup {
        title: qsTr("Leaving")

        SettingRow {
            label: qsTr("Delete your Portal account")
            description: qsTr("Removes everything Portal keeps about you. Friends lose you from their lists. Your Minecraft account and everything on this PC stay as they are.")
            keywords: "delete account remove data erase gdpr close"
            dim: !pane.on

            Button {
                objectName: "portalDelete"
                enabled: pane.on
                variant: "danger"
                iconName: "trash-2"
                text: qsTr("Delete")
                onClicked: deleteDialog.open()
            }
        }
    }
}
