import QtQuick
import Portal
import Portal.Backend

// Your Portal account: the Minecraft account you play on, known to Portal so
// friends can find you by name and your things follow you to another PC.
SettingsSection {
    id: pane

    title: qsTr("Portal account")
    intro: qsTr("Friends by Minecraft name, playing in each other's worlds, and what follows you to another PC. It uses the Minecraft account you play on; there is no second account and no password.")

    // Not called state: every item already has one of those.
    readonly property string step: Together.state
    readonly property bool on: Together.signedIn
    readonly property var modrinth: Together.modrinth
    readonly property bool modrinthLinked: String(modrinth.name || "").length > 0

    facts: SettingsFacts {
        SettingsFact {
            label: pane.on ? qsTr("Signed in as") : qsTr("Portal account")
            display: false
            value: pane.on ? Together.name
                 : pane.step === "connecting" ? qsTr("Signing in")
                 : pane.step === "noAccount" ? qsTr("Needs a Minecraft account")
                 : pane.step === "failed" && Together.accountStale ? qsTr("Waiting for your Minecraft sign-in")
                 : pane.step === "failed" ? qsTr("Not signed in")
                 : qsTr("Off")
        }
        SettingsFact {
            label: qsTr("Friends see")
            display: false
            value: !pane.on ? qsTr("Nothing") : Together.prefs.presence === "nobody" ? qsTr("Nothing") : Settings.showPlaying ? qsTr("What you play") : qsTr("Only that you are online")
        }
        SettingsFact {
            label: qsTr("Who can join your world")
            display: false
            value: !pane.on || Together.audience === "off" ? qsTr("Nobody") : Together.audience === "friends" ? qsTr("Friends") : qsTr("Ask me")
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
            // Not the name itself: in grey it would look already filled in.
            placeholderText: qsTr("Your Minecraft name")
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

    // A code from the website signs a browser in to this account. Whoever holds that browser is in, so the
    // launcher asks once more and says what it means before it does it.
    Dialog {
        id: webCodeDialog

        property string code: ""

        title: qsTr("Sign in the browser showing %1?").arg(code)
        subtitle: qsTr("That browser can then see and download what Portal keeps about you, and delete your account. Only go on if the code is on portallauncher.com, on a screen in front of you. Nobody from Portal will ever ask you to type a code.")
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: webCodeDialog.close()
            },
            Button {
                objectName: "portalWebCodeConfirm"
                variant: "primary"
                iconName: "log-in"
                text: qsTr("Sign that browser in")
                onClicked: {
                    Together.approveWebCode(webCodeDialog.code)
                    webCodeDialog.close()
                }
            }
        ]
    }

    Connections {
        target: Together
        function onWebCodeAnswered(ok) {
            if (ok)
                webCode.text = ""
        }
    }

    SettingsGroup {
        title: qsTr("Account")

        SettingsToggleRow {
            label: qsTr("Use a Portal account")
            answers: qsTr("portal account; sign in; friends; turn off account; log out of portal")
            description: qsTr("On, Portal's service knows your Minecraft name and ID, so friends can find you by name. It checks with Minecraft's own services that the account is yours; your Microsoft sign-in stays on this PC and Portal never sees it. It also keeps your play statistics unless you turn them off below, and Portal's admin can see them. Off, nothing about you is sent and friends see you as gone.")
            keywords: "portal account sign in out online friends service cloud"
            switchName: "portalAccountSwitch"
            checked: Together.enabled
            onFlipped: on => Together.enabled = on

            notes: SettingsNote {
                visible: text.length > 0
                busy: pane.step === "connecting"
                tone: pane.step === "failed" ? "warning" : pane.step === "signedIn" ? "good" : "plain"
                text: !Together.available ? qsTr("This build of Portal has no account service built in.")
                    : pane.step === "noAccount" ? qsTr("Add a Minecraft account first, under Accounts.")
                    : pane.step === "connecting" ? qsTr("Signing in.")
                    : pane.step === "failed" && Together.accountStale ? qsTr("Your Minecraft sign-in ran out. Sign in again and Portal follows by itself.")
                    : pane.step === "failed" && Together.downForAll === "portal" ? qsTr("Portal's service is down for everyone right now, not only on this PC. It signs you in again by itself when it is back.")
                    : pane.step === "failed" && Together.downForAll === "minecraft" ? qsTr("Microsoft's sign-in is down for everyone right now, not only on this PC. Portal signs you in by itself when it is back.")
                    : pane.step === "failed" ? (Together.problem.length > 0 ? Together.problem : qsTr("Portal could not be reached."))
                    : pane.step === "signedIn" ? (Together.online ? qsTr("Signed in as %1.").arg(Together.name) : qsTr("Signed in as %1. The live line is reconnecting.").arg(Together.name))
                    : ""
                // One way out for each state, the same one Home and Friends offer. Trying Portal again cannot
                // help while the Minecraft sign-in itself has run out: that is signed in again instead.
                actionText: !Together.available ? ""
                          : pane.step === "noAccount" ? qsTr("Add an account")
                          : pane.step !== "failed" ? ""
                          : Together.accountStale ? qsTr("Sign in again")
                          : Together.outdated ? qsTr("Check for updates")
                          : Together.downForAll.length > 0 ? qsTr("See status") : qsTr("Try again")
                onTriggered: {
                    if (pane.step === "noAccount") {
                        SettingsUi.openSection("accounts")
                    } else if (Together.accountStale) {
                        SettingsUi.openSection("accounts")
                        Accounts.beginSignIn((Accounts.active && Accounts.active.accountId) || "")
                    } else if (Together.outdated) {
                        Settings.checkForUpdates()
                    } else if (Together.downForAll.length > 0) {
                        App.openExternal("https://portallauncher.com/status")
                    } else {
                        Together.retry()
                    }
                }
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
            label: qsTr("Sign in on the website with a code")
            description: qsTr("Opened portallauncher.com by itself, on this PC or on your phone? It shows a code. Type it here and that browser is signed in as you.")
            keywords: "website code sign in phone browser device pair link"
            dim: !pane.on

            Row {
                spacing: 8

                TextField {
                    id: webCode
                    objectName: "portalWebCode"
                    width: 132
                    enabled: pane.on
                    placeholderText: qsTr("ABCD-EFGH")
                    maximumLength: 12
                    Accessible.name: qsTr("Code from the website")
                    onAccepted: webCodeGo.clicked()
                }
                Button {
                    id: webCodeGo
                    objectName: "portalWebCodeGo"
                    enabled: pane.on && Together.looksLikeWebCode(webCode.text)
                    text: qsTr("Sign in")
                    onClicked: {
                        if (!enabled)
                            return
                        const plain = webCode.text.toUpperCase().replace(/[^A-Z0-9]/g, "")
                        webCodeDialog.code = plain.slice(0, 4) + "-" + plain.slice(4)
                        webCodeDialog.open()
                    }
                }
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

        SettingRow {
            id: packsRow

            property string chosen: ""
            readonly property var chosenInstance: chosen.length > 0 ? Library.byId(chosen) : null

            label: qsTr("Your instances on your other PCs")
            answers: qsTr("move my modpack to another computer; same instance on laptop; copy pack to new pc")
            description: qsTr("Save an instance to your account and fetch it on another PC. Portal saves the list of what to download, not the files, so worlds and configs stay on this PC.")
            keywords: "packs instances other pc computer laptop cloud copy move transfer modpack"
            dim: !pane.on

            Select {
                id: packPicker
                objectName: "portalPackPicker"
                width: 220
                popupWidth: 340
                enabled: pane.on && Library.count > 0
                searchable: Library.count > 8
                searchPlaceholder: qsTr("Search instances")
                model: Library.all
                textRole: "name"
                displayText: packsRow.chosenInstance ? packsRow.chosenInstance.name : qsTr("Choose an instance")
                currentIndex: packsRow.chosenInstance ? Library.all.indexOf(packsRow.chosenInstance) : -1
                Accessible.name: qsTr("Instance to save to your account")
                onActivated: index => {
                    packsRow.chosen = Library.all[index].instanceId
                    currentIndex = Qt.binding(() => packsRow.chosenInstance ? Library.all.indexOf(packsRow.chosenInstance) : -1)
                }
            }
            Button {
                objectName: "portalPackSave"
                enabled: pane.on && packsRow.chosenInstance !== null && Together.packBusy.length === 0
                busy: packsRow.chosen.length > 0 && Together.packBusy === packsRow.chosen
                iconName: "cloud-upload"
                text: qsTr("Save")
                tip: qsTr("Looks up each file, which takes a moment for a big instance")
                onClicked: Together.savePack(packsRow.chosen)
            }

            below: Column {
                visible: Together.packs.length > 0
                width: parent ? parent.width : 0
                spacing: 2

                Repeater {
                    model: Together.packs

                    Item {
                        id: kept
                        required property var modelData

                        readonly property bool here: String(modelData.instanceId || "").length > 0
                        readonly property int leftOut: modelData.left ? modelData.left.length : 0

                        width: parent.width
                        height: Math.max(52, keptWords.height + 16)

                        Column {
                            id: keptWords
                            width: parent.width - keptActions.width - 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2

                            Label {
                                width: parent.width
                                text: kept.modelData.name
                                role: "strong"
                            }
                            Label {
                                id: keptFacts
                                width: parent.width
                                role: "small"
                                color: Theme.textMuted
                                maximumLineCount: 2
                                wrapMode: Text.WordWrap
                                text: {
                                    const parts = [qsTr("Minecraft %1").arg(kept.modelData.minecraft)]
                                    if (kept.modelData.loaderName)
                                        parts.push(kept.modelData.loaderName)
                                    parts.push(qsTr("%Ln files", "", kept.modelData.mods))
                                    if (kept.leftOut > 0)
                                        parts.push(qsTr("%Ln more only on the PC it came from", "", kept.leftOut))
                                    if (kept.here)
                                        parts.push(qsTr("saved from this PC"))
                                    return parts.join(" \u00b7 ")
                                }
                            }
                        }
                        Row {
                            id: keptActions
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Button {
                                objectName: "portalPackGet-" + kept.modelData.key
                                visible: !kept.here
                                size: "sm"
                                variant: "primary"
                                iconName: "download"
                                text: qsTr("Get it here")
                                busy: Together.packBusy === kept.modelData.key
                                enabled: Together.packBusy.length === 0
                                tip: kept.leftOut > 6 ? qsTr("Not carried: %1, and %n more", "", kept.leftOut - 6).arg(kept.modelData.left.slice(0, 6).join(", "))
                                   : kept.leftOut > 0 ? qsTr("Not carried: %1").arg(kept.modelData.left.join(", ")) : ""
                                Accessible.name: qsTr("Get %1 on this PC").arg(kept.modelData.name)
                                onClicked: Together.getPack(kept.modelData.key)
                            }
                            Button {
                                visible: kept.here
                                size: "sm"
                                iconName: "refresh-cw"
                                text: qsTr("Save again")
                                busy: Together.packBusy === kept.modelData.instanceId
                                enabled: Together.packBusy.length === 0
                                tip: qsTr("Replaces what the account has with how the instance is now")
                                Accessible.name: qsTr("Save %1 again").arg(kept.modelData.name)
                                onClicked: Together.savePack(kept.modelData.instanceId)
                            }
                            Button {
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Remove")
                                tip: kept.here ? qsTr("Takes it off your account. The instance on this PC stays, and you can save it again.")
                                               : qsTr("Takes it off your account. It can only be saved again from the PC it came from.")
                                Accessible.name: qsTr("Remove %1 from your account").arg(kept.modelData.name)
                                onClicked: Together.forgetPack(kept.modelData.key)
                            }
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Friends")

        SettingsChoiceRow {
            label: qsTr("Who can send you friend requests")
            description: qsTr("With Nobody, requests stop showing up here. People who try are not told; what they sent waits unseen and shows up if you switch back.")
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
                ? qsTr("Connected as %1. Shared packs are kept on Modrinth. Portal looked at your Modrinth friends once, when you connected, and does not look again; it keeps your Modrinth name, not your Modrinth sign-in, so a new PC asks you to sign in to Modrinth there.").arg(pane.modrinth.name)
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
                       : qsTr("Friends can ask, and you answer in Portal. A yes counts until you leave that world. Until you let someone in, it is not open at all.")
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
            description: qsTr("On for a Portal account until you turn it off. Keeps each session with your account: when and how long, the pack and its mods, how long it took to start, the public servers you joined and the friends you played with, and Minecraft's own counts such as blocks mined and advancements earned. Never world names, seeds, coordinates or chat. You can see it on the website, and so can Portal's admin. Turning it off stops the recording, and Remove deletes what was kept.")
            keywords: "statistics stats wrapped year review playtime tracking hours sessions admin privacy opt out"
            switchName: "portalStats"
            dim: !pane.on
            checked: pane.on && Together.prefs.stats !== false
            onFlipped: on => Together.setPref("stats", on)

            notes: SettingsNote {
                visible: pane.on && Together.prefs.stats !== false
                text: qsTr("Sessions played without a connection wait on this PC and are sent with the next one.")
                actionText: qsTr("See my year")
                actionIcon: "external-link"
                onTriggered: Together.openWebsite()
            }
        }

        SettingRow {
            label: qsTr("Remove my statistics")
            description: qsTr("Deletes every session, every world and server count, and what helping make Portal better sent. The switches decide whether anything new is kept.")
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

    SettingsGroup {
        title: qsTr("Making Portal better")

        SettingsToggleRow {
            label: qsTr("Help make Portal better")
            answers: qsTr("telemetry; analytics; usage data; crash reports; diagnostics")
            description: qsTr("New accounts start with this off. Sends how often you use Portal's features, what kind of PC you have (system, memory and how much the game gets, processor cores, graphics brand, screens, Java, Portal's version and your country), when you first had an instance, pressed Play and got into a game, how each start of the game went, how long it took and what stopped it, whether the PC or Portal went off while you played, whether a server's numbers were counted, how each session ended, and when a game crashes, when it was, the Minecraft version and loader, the exit code, the mod it came down to and whether Fix it worked. Portal's admin can see it. Never files, logs or chat. It has nothing to do with your play statistics: either can be on without the other. Turning it off stops the sending and deletes what was sent before.")
            keywords: "telemetry analytics usage data crash reports diagnostics features pc hardware privacy opt in"
            switchName: "portalHelp"
            dim: !pane.on
            checked: pane.on && Together.helpAnswer === "yes"
            onFlipped: on => Together.answerHelp(on, false) // the names have a switch and words of their own

            notes: SettingsNote {
                visible: pane.on && (Together.helpWaiting || (Together.helpKnown && Together.helpAnswer.length === 0))
                text: !Together.helpWaiting
                    ? qsTr("You have not answered this yet, so nothing of the kind is sent.")
                    : Together.helpAnswer === "yes"
                    ? (Together.online ? qsTr("Portal's service did not take this yet. It is asked again later, and nothing is sent before then.")
                                       : qsTr("Portal's service has not heard this yet. It is told when you are connected, and nothing is sent before then."))
                    : (Together.online ? qsTr("Portal's service did not take this yet. It is asked again later. This PC has stopped sending already.")
                                       : qsTr("Portal's service has not heard this yet. It is told when you are connected. This PC has stopped sending already."))
            }
        }
        SettingsToggleRow {
            readonly property bool helping: pane.on && Together.helpAnswer === "yes"
            label: qsTr("Name my processor and graphics card")
            description: qsTr("Adds the names of your processor and graphics cards, such as AMD Ryzen 7 5800X, and which card the game ran on, so trouble with one kind of hardware can be found. Never a serial number, or the name of your PC or of you. Turning it off removes the names that were sent.")
            keywords: "cpu gpu processor graphics card hardware names telemetry privacy"
            switchName: "portalHelpNames"
            dim: !helping
            checked: helping && Together.namesAnswer === "yes"
            onFlipped: on => Together.answerNames(on)

            notes: SettingsNote {
                visible: pane.on && Together.helpAnswer === "yes" && Together.namesAnswer.length === 0
                text: qsTr("You have not answered this yet, so no names are sent.")
            }
        }
    }

    SettingsGroup {
        title: qsTr("What Portal holds about you")

        SettingRow {
            label: qsTr("What Portal has right now")
            answers: qsTr("what does portal know about me; what data is stored; my data; gdpr")
            description: qsTr("Asks Portal's service what it keeps with your account. Your account on the website shows the same, and lets you download all of it.")
            keywords: "data stored privacy holds keeps know about me gdpr export download transparency"
            dim: !pane.on

            Button {
                objectName: "portalHeld"
                enabled: pane.on
                busy: Together.heldState === "looking"
                iconName: Together.heldState === "known" ? "refresh-cw" : "eye"
                text: Together.heldState === "known" ? qsTr("Look again") : qsTr("Show")
                onClicked: Together.lookUpHeld()
            }

            notes: SettingsNote {
                visible: Together.heldState === "failed"
                tone: "warning"
                text: qsTr("Portal's service did not answer. Nothing was changed; try again in a moment.")
            }

            below: SettingsHeldList {}
        }
    }

    Dialog {
        id: forgetDialog

        title: qsTr("Remove your play statistics?")
        subtitle: qsTr("Every session, every world and server count, and what helping make Portal better sent is deleted from your account for good. Your worlds and the play time Portal shows on this PC stay.")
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
                // Red at rest only in the dialog that asks; here it is one row among many.
                variant: "dangerQuiet"
                iconName: "trash-2"
                text: qsTr("Delete")
                onClicked: deleteDialog.open()
            }
        }
    }
}
