import QtQuick
import Portal
import Portal.Backend

// Everything about who you are: the accounts Portal plays and shares with, and your Portal account, which is the
// Minecraft account you play on, known to Portal so that friends find you by name and your things follow you.
SettingsSection {
    id: pane

    title: qsTr("Account")
    intro: Together.available ? qsTr("Your accounts, what your friends see, and what syncs to your other PCs. Your Portal account is your Minecraft account, with no extra password.")
                              : qsTr("The accounts you play with, and the Modrinth account your friends see.")

    // To another page of the launcher.
    signal navigate(string page, var args)

    // Not called state: every item already has one of those.
    readonly property string step: Together.state
    readonly property bool on: Together.signedIn

    // The rows other pages lead to, by name.
    function rowOf(name) {
        return name === "profile" ? whoRow : name === "ended" ? endedWorldsRow : null
    }
    // Portal's account is in use here, also while it is still signing in or Portal is down: what it is for stays true.
    readonly property bool uses: Together.available && Together.enabled
    readonly property var modrinth: Together.modrinth
    readonly property bool modrinthLinked: String(modrinth.name || "").length > 0

    readonly property bool waiting: Accounts.signInState === "waiting"
    readonly property bool failed: Accounts.signInState === "failed"
    // Microsoft has answered: there is a code to enter.
    readonly property bool hasCode: waiting && Accounts.signInCode.length > 0
    // "microsoft.com/link", for saying where the code goes.
    readonly property string signInPlace: Accounts.signInUrl.replace(/^https?:\/\/(www\.)?/, "").replace(/\/$/, "")

    facts: SettingsFacts {
        visible: Together.available && shownCount > 0
        height: visible ? implicitHeight : 0
        SettingsFact {
            label: qsTr("Portal account")
            display: false
            value: pane.on ? qsTr("Signed in")
                 : pane.step === "connecting" ? qsTr("Signing in")
                 : pane.step === "noAccount" ? qsTr("Needs a Minecraft account")
                 : pane.step === "failed" && Together.accountStale ? qsTr("Waiting for your Minecraft sign-in")
                 : pane.step === "failed" ? qsTr("Not signed in")
                 : qsTr("Off")
        }
        SettingsFact {
            label: qsTr("Friends see")
            display: false
            value: !pane.on ? qsTr("Nothing") : Together.prefs.presence === "nobody" ? qsTr("Nothing")
                 // While a game runs, what they see right now.
                 : Together.shown.state === "playing" && (Together.shown.playing || "").length > 0 ? (Together.shown.playing.length > 24 ? Together.shown.playing.slice(0, 23).trim() + "\u2026" : Together.shown.playing)
                 : Settings.showPlaying ? qsTr("What you play") : qsTr("Only that you are online")
        }
        SettingsFact {
            label: qsTr("Can join your world")
            display: false
            value: !pane.on || Together.audience === "off" ? qsTr("Nobody") : Together.audience === "friends" ? qsTr("Friends") : qsTr("Ask me")
        }
    }

    Dialog {
        id: deleteDialog

        title: qsTr("Delete your Portal account?")
        subtitle: qsTr("Your friends list, what you saved to the account and your statistics are deleted from Portal. This can't be undone. Nothing is deleted from this PC, and your Minecraft account isn't affected. Type %1 to confirm.").arg(Together.name)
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
        SettingsNote {
            objectName: "deleteAccountCopy"
            busy: Together.copying
            tone: Together.copyFile.length > 0 ? "good" : "plain"
            iconName: Together.copyFile.length > 0 ? "check" : "download"
            text: Together.copying ? qsTr("Saving a copy to your Downloads folder.")
                : Together.copyFile.length > 0 ? qsTr("A copy is in your Downloads folder.") : qsTr("You can keep a copy of everything first.")
            actionText: Together.copying || Together.copyFile.length > 0 ? "" : qsTr("Download everything")
            onTriggered: Together.downloadEverything()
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
                text: qsTr("Delete permanently")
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

    // First, because everything else rests on it: the Minecraft account is who you are, here and on Portal. All of it
    // works without a Portal account.
    SettingsGroup {
        title: qsTr("Connections")

        Repeater {
            model: Accounts.all

            SettingRow {
                id: accountRow

                required property var modelData
                required property int index

                readonly property bool expired: modelData.status === "expired"
                readonly property bool renewing: pane.waiting && Accounts.signInAccount === modelData.accountId
                // Instances that start with this one whichever is the default.
                readonly property int always: Library.revision >= 0 && Accounts.count > 1 ? Accounts.instancesOf(modelData.accountId) : 0

                label: modelData.name
                // Each row is named for its account; a search finds them all under one name.
                searchName: qsTr("Signed-in accounts")
                description: renewing ? qsTr("Signing in again. The code is just below.")
                           : modelData.checking ? qsTr("Checking the sign-in with Microsoft.")
                           : expired ? qsTr("Sign in again before you can play with this account.")
                           : always > 0 ? qsTr("%1 account, always used by %Ln instances", "", always).arg(modelData.kind)
                           : qsTr("%1 account").arg(modelData.kind)
                keywords: "account microsoft minecraft sign in out default order move up down refresh check " + modelData.kind
                answers: qsTr("sign out; log out; remove an account; switch account")
                textMinimum: 200

                lead: Avatar {
                    name: accountRow.modelData.name
                    image: accountRow.modelData.head ?? ""
                    size: 36
                }

                badges: [
                    SettingsTag {
                        visible: accountRow.modelData.active
                        text: qsTr("Default")
                        tone: Theme.accentText
                        filled: true
                    },
                    SettingsTag {
                        visible: accountRow.expired
                        text: qsTr("Sign-in expired")
                        tone: Theme.warning
                        filled: true
                    }
                ]

                Button {
                    visible: accountRow.expired
                    size: "sm"
                    enabled: !pane.waiting
                    busy: accountRow.renewing
                    text: qsTr("Sign in again")
                    onClicked: Accounts.beginSignIn(accountRow.modelData.accountId)
                }
                Button {
                    objectName: "accountDefault-" + accountRow.index
                    visible: !accountRow.modelData.active && !accountRow.expired
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Set default")
                    onClicked: Accounts.setDefault(accountRow.modelData.accountId)
                }
                Button {
                    objectName: "accountSignOut-" + accountRow.index
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Sign out")
                    tip: accountRow.always > 0 ? qsTr("Remove this account from this PC. Its %Ln instances then start with the default account.", "", accountRow.always)
                                               : qsTr("Remove this account from this PC")
                    onClicked: {
                        const account = accountRow.modelData
                        const at = accountRow.index
                        Accounts.signOut(account.accountId)
                        SettingsUi.offerUndo(qsTr("Signed out of %1").arg(account.name), () => Accounts.restore(account, at))
                    }
                }
                // The things done once in a while: checking the sign-in, and the order the
                // accounts are offered in.
                IconButton {
                    id: moreButton
                    objectName: "accountMore-" + accountRow.index
                    extent: Theme.controlHeightSm
                    iconName: "ellipsis"
                    tip: qsTr("More for %1").arg(accountRow.modelData.name)
                    onClicked: accountMenu.popup(moreButton, moreButton.width - accountMenu.width, moreButton.height + 4)

                    Menu {
                        id: accountMenu

                        MenuItem {
                            objectName: "accountRefresh-" + accountRow.index
                            visible: accountRow.modelData.microsoft
                            enabled: !accountRow.modelData.checking && !pane.waiting
                            iconName: "refresh-cw"
                            text: qsTr("Check sign-in now")
                            onTriggered: Accounts.refresh(accountRow.modelData.accountId)
                        }
                        MenuItem {
                            objectName: "accountUp-" + accountRow.index
                            enabled: accountRow.index > 0
                            iconName: "arrow-up"
                            text: qsTr("Move up")
                            onTriggered: Accounts.move(accountRow.modelData.accountId, -1)
                        }
                        MenuItem {
                            objectName: "accountDown-" + accountRow.index
                            enabled: accountRow.index < Accounts.count - 1
                            iconName: "arrow-down"
                            text: qsTr("Move down")
                            onTriggered: Accounts.move(accountRow.modelData.accountId, 1)
                        }
                    }
                }
            }
        }

        // The sign-in itself, while one is going on: first the wait for Microsoft's
        // code, then the code and where it goes, or what went wrong.
        SettingRow {
            id: signInRow
            objectName: "signInRow"
            present: pane.waiting || pane.failed
            label: pane.failed ? qsTr("Signing in did not work")
                 : pane.hasCode && Pad.bigScreen ? qsTr("Enter this code on Microsoft's page")
                 : pane.hasCode ? qsTr("Finish signing in on Microsoft's page")
                 : qsTr("Asking Microsoft for a sign-in code")
            description: pane.failed ? Accounts.signInError
                       // Started from Steam's controller interface, a browser on this screen is hard to work with a pad.
                       : pane.hasCode && Pad.bigScreen ? qsTr("Go to %1 on your phone or another computer and enter the code. Sign in there with the Microsoft account that owns Minecraft, and this page updates by itself.").arg(pane.signInPlace)
                       : pane.hasCode ? qsTr("Your browser opened %1. Sign in there with the Microsoft account that owns Minecraft, and this page updates by itself. If it asks for a code, use this one.").arg(pane.signInPlace)
                       : qsTr("This only takes a moment.")
            keywords: "account microsoft sign in code device login"
            iconName: pane.failed ? "circle-alert" : "key-round"
            leadWidth: 36
            // The code is what the player waits for.
            onPresentChanged: if (present) SettingsUi.followRow(signInRow)
            readonly property bool coded: pane.hasCode
            onCodedChanged: if (coded) SettingsUi.followRow(signInRow)

            Button {
                visible: pane.failed
                objectName: "signInRetry"
                text: qsTr("Try again")
                onClicked: Accounts.beginSignIn(Accounts.signInAccount)
            }
            Button {
                objectName: "signInGuide"
                visible: pane.failed
                variant: "ghost"
                text: qsTr("What to try")
                Accessible.name: qsTr("What to try when signing in fails, opens in your browser")
                onClicked: Guides.open("sign-in-trouble")
            }
            Button {
                objectName: "signInCancel"
                variant: "ghost"
                text: pane.failed ? qsTr("Close") : qsTr("Cancel")
                onClicked: Accounts.cancelSignIn()
            }

            notes: SettingsNote {
                visible: pane.waiting
                busy: true
                text: pane.hasCode ? (Pad.bigScreen ? qsTr("Waiting for you to finish signing in.") : qsTr("Waiting for you to finish in your browser.")) : qsTr("Waiting for Microsoft.")
            }

            below: Row {
                visible: pane.hasCode
                spacing: 10

                Rectangle {
                    width: codeText.implicitWidth + 36
                    height: 46
                    radius: Theme.radius
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.lineStrong

                    Text {
                        id: codeText
                        objectName: "signInCode"
                        anchors.centerIn: parent
                        text: Accounts.signInCode
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: 22
                        font.weight: Font.Medium
                        font.letterSpacing: 3
                        Accessible.role: Accessible.StaticText
                        Accessible.name: qsTr("Sign-in code %1").arg(Accounts.signInCode.split("").join(" "))
                    }
                }
                Button {
                    objectName: "signInCopy"
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "copy"
                    text: qsTr("Copy code")
                    onClicked: {
                        Accounts.copySignInCode()
                        App.toast("success", qsTr("Code copied"), "")
                    }
                }
                Button {
                    objectName: "signInOpen"
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "ghost"
                    text: qsTr("Open the page again")
                    trailingIconName: "arrow-up-right"
                    tip: Accounts.signInLink
                    onClicked: Accounts.openSignInPage()
                }
            }
        }

        SettingRow {
            present: Accounts.count > 0
            label: qsTr("Ask who is playing at every start")
            description: Accounts.hasDefault ? qsTr("Off, a game starts with the default account unless its instance picks another.")
                                             : qsTr("No account is the default. Portal asks which one to use each time a game starts.")
            keywords: "no default account ask every time choose which profile start none"
            leadWidth: 36
            iconName: "circle-help"

            Switch {
                id: askSwitch
                objectName: "noDefaultSwitch"
                checked: !Accounts.hasDefault
                Accessible.name: qsTr("Ask who is playing at every start")
                onToggled: {
                    if (checked)
                        Accounts.clearDefault()
                    else
                        Accounts.setDefault(Accounts.all[0].accountId)
                    checked = Qt.binding(() => !Accounts.hasDefault)
                }
            }
        }

        SettingRow {
            label: Accounts.count === 0 ? qsTr("Add your Minecraft account") : qsTr("Add another account")
            description: qsTr("Microsoft gives Portal a short code, and you enter it on Microsoft's own page in your browser. Your password goes to Microsoft and never passes through Portal.")
            keywords: "account microsoft add sign in login new code"
            leadWidth: 36
            iconName: "user-round-plus"

            Button {
                objectName: "addAccountButton"
                variant: Accounts.count === 0 ? "primary" : "secondary"
                enabled: !pane.waiting
                iconName: "plus"
                text: qsTr("Add account")
                onClicked: Accounts.beginSignIn("")
            }

            notes: [
                SettingsNote {
                    visible: Accounts.count === 0 && Accounts.signInState === "idle"
                    tone: "warning"
                    text: qsTr("You need an account that owns Minecraft before you can play.")
                },
                SettingsNote {
                    objectName: "signInKeeping"
                    readonly property string kept: Accounts.signInKeeping
                    tone: kept === "unopened" ? "warning" : "plain"
                    iconName: kept === "unopened" ? "triangle-alert" : kept === "sealed" ? "shield-check" : "info"
                    text: kept === "sealed" ? qsTr("Your sign-ins are encrypted by Windows. Only your own Windows user on this PC can open them.")
                        : kept === "unopened" ? qsTr("Windows could not open the Modrinth sign-in, an API key or the proxy password saved here. It is still kept. Sign in or enter it again where you need it.")
                        : kept === "unsealed" ? qsTr("Your sign-ins are saved in Portal's folder on this PC. Windows hasn't encrypted all of them yet. Portal tries again automatically.")
                        : kept === "portable" ? qsTr("This Portal is portable, so your sign-ins are stored in its folder. Anyone who has the folder can use them.")
                        : qsTr("Your sign-ins are kept in a file that only your own user on this computer can read.")
                }
            ]
        }

        // One row for Modrinth, wherever its name is kept: signed in on this PC, and connected to the Portal account so
        // that friends come across and every PC knows it.
        SettingRow {
            id: modrinthRow
            readonly property bool here: Accounts.modrinthSignedIn
            readonly property bool linked: pane.uses && pane.modrinthLinked
            // Connecting is Portal's to do, and waits until it is there. Signing in here never does.
            readonly property bool connects: pane.uses && pane.on && !linked
            readonly property string who: here ? Accounts.modrinthName : linked ? pane.modrinth.name : ""

            label: qsTr("Modrinth")
            answers: qsTr("sign out of modrinth; connect modrinth; modrinth friends")
            description: Accounts.modrinthSigningIn ? qsTr("Finish signing in in your browser. Modrinth’s page says Modrinth App where it means Portal, so if it waits there, press its button and let the browser open Portal.")
                       : linked && here ? qsTr("Connected as %1. Packs you share are stored on Modrinth. Portal checked your Modrinth friends once, when you connected.").arg(who)
                       : linked ? qsTr("Connected as %1, but not signed in on this PC. Sign in here to share packs from it.").arg(who)
                       : here && pane.uses && !connects ? (pane.step === "noAccount" ? qsTr("Signed in on this PC as %1. Add a Minecraft account to connect it to Portal.") : pane.step === "connecting" ? qsTr("Signed in on this PC as %1. Connect it to Portal, and Modrinth friends who connect theirs become your friends here.") : qsTr("Signed in on this PC as %1. You can connect it when Portal is online again.")).arg(who)
                       : here && pane.uses ? qsTr("Signed in on this PC as %1. Connect it to Portal, and Modrinth friends who connect theirs become your friends here.").arg(who)
                       : here ? qsTr("Signed in as %1. Friends see you under this name, and packs you share are kept there.").arg(who)
                       : pane.uses && !connects && pane.step === "noAccount" ? qsTr("Optional. You need it to share packs, which are stored on Modrinth. Sign in now, and connect it after you add a Minecraft account.")
                       : pane.uses && !connects && pane.step !== "connecting" ? qsTr("Optional. You need it to share packs, which are stored on Modrinth. Sign in now, and connect it when Portal is online again.")
                       : pane.uses ? qsTr("Optional. You need it to share packs, which are stored on Modrinth. Connecting also checks your Modrinth friends once and adds the ones who connected theirs too.")
                       : qsTr("Sign in to see friends, join their packs and share your own. Your friends can use any launcher that supports Modrinth.")
            keywords: "modrinth connect link friends import shared packs sharing account sign in sign out log out"

            lead: Image {
                width: 36
                height: 36
                source: "../images/launchers/modrinth.png"
                sourceSize: Qt.size(72, 72)
            }

            Button {
                objectName: "modrinthButton"
                visible: !Accounts.modrinthSigningIn && !(modrinthRow.here && pane.uses && !modrinthRow.connects)
                enabled: Together.bringing.length === 0
                busy: Together.bringing === "modrinth"
                iconName: modrinthRow.connects ? "link" : ""
                variant: modrinthRow.here && !pane.uses ? "ghost" : "secondary"
                size: modrinthRow.here && !pane.uses ? "sm" : "md"
                text: modrinthRow.linked ? qsTr("Sign in here") : modrinthRow.connects ? qsTr("Connect") : modrinthRow.here ? qsTr("Sign out") : qsTr("Sign in")
                onClicked: {
                    if (modrinthRow.linked)
                        Accounts.modrinthSignIn()
                    else if (modrinthRow.connects)
                        Together.connectModrinth()
                    else if (modrinthRow.here)
                        Accounts.modrinthSignOut()
                    else
                        Accounts.modrinthSignIn()
                }
            }
            ModrinthLinkButton {
                visible: Accounts.modrinthSigningIn
                copyLink: () => Accounts.copyModrinthLink()
            }
            Button {
                visible: Accounts.modrinthSigningIn
                text: qsTr("Cancel")
                onClicked: Accounts.modrinthCancelSignIn()
            }
            IconButton {
                id: modrinthMore
                objectName: "modrinthMore"
                visible: pane.uses && (modrinthRow.here || modrinthRow.linked) && !Accounts.modrinthSigningIn
                extent: Theme.controlHeightSm
                iconName: "ellipsis"
                tip: qsTr("More for Modrinth")
                onClicked: modrinthMenu.popup(modrinthMore, modrinthMore.width - modrinthMenu.width, modrinthMore.height + 4)

                Menu {
                    id: modrinthMenu

                    // Two things, and each does only what it says.
                    MenuItem {
                        objectName: "portalModrinth"
                        visible: modrinthRow.linked
                        enabled: pane.on && Together.bringing.length === 0
                        iconName: "unlink"
                        text: qsTr("Disconnect from Portal")
                        onTriggered: Together.disconnectModrinth()
                    }
                    MenuItem {
                        objectName: "modrinthSignOutHere"
                        visible: modrinthRow.here
                        iconName: "log-out"
                        text: qsTr("Sign out on this PC")
                        onTriggered: Accounts.modrinthSignOut()
                    }
                }
            }

            below: Column {
                visible: Together.waitingFor.length > 0
                width: parent ? parent.width : 0
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("Modrinth friends who haven't connected their account yet. Removing someone here changes nothing on Modrinth.")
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

        SettingsDriveRow {
            label: qsTr("Google Drive")
            searchNeeds: "drive"
            keywords: "google drive connect cloud storage shared world offline host friends disconnect delete"
            answers: qsTr("play while the host is offline; disconnect google drive; where are shared worlds kept")
        }

        SettingsEndedWorldsRow {
            id: endedWorldsRow
            label: qsTr("Worlds you can get back")
            searchNeeds: "ended"
            keywords: "google drive ended deleted shared world restore recover 30 days"
            answers: qsTr("get a shared world back; delete a world from google drive")
        }

        SettingRow {
            id: offlineRow

            property string problem: ""

            function add() {
                problem = SettingsUi.more.addOfflineAccount(offlineName.text)
                if (problem.length > 0)
                    return
                App.toast("success", qsTr("%1 added as an offline account").arg(offlineName.text.trim()), "")
                offlineName.clear()
            }

            label: qsTr("Add an offline account")
            description: qsTr("A name without a sign-in, for playing alone, on a LAN, or on a test server that doesn't check accounts. It can't join normal servers.")
            keywords: "offline account name lan cracked test local username"
            iconName: "wifi-off"
            leadWidth: 36
            advanced: true

            TextField {
                id: offlineName
                objectName: "offlineName"
                width: 170
                maximumLength: 16
                placeholderText: qsTr("Player name")
                invalid: offlineRow.problem.length > 0
                Accessible.name: qsTr("Name for the offline account")
                onTextEdited: offlineRow.problem = ""
                onAccepted: offlineRow.add()
            }
            Button {
                objectName: "offlineAdd"
                iconName: "plus"
                text: qsTr("Add")
                enabled: offlineName.text.trim().length > 0
                onClicked: offlineRow.add()
            }

            notes: SettingsNote {
                visible: offlineRow.problem.length > 0
                tone: "danger"
                text: offlineRow.problem
            }
        }

        SettingsTextRow {
            label: qsTr("Sign in to Modrinth with a token")
            description: qsTr("A personal access token made on Modrinth's site, for when the browser sign-in cannot be used. Emptying the field signs you out.")
            keywords: "modrinth token pat personal access api key"
            iconName: "key-round"
            leadWidth: 36
            store: SettingsUi.more
            settingKey: "modrinthToken"
            secret: true
            mono: true
            fieldWidth: 250
            placeholder: qsTr("No token")
        }
    }

    SettingsGroup {
        title: qsTr("Portal account")

        SettingsToggleRow {
            present: Together.available
            label: qsTr("Use a Portal account")
            answers: qsTr("portal account; sign in; friends; turn off account; log out of portal")
            description: qsTr("Friends can find you by your Minecraft name, and your settings and saved instances are available on your other PCs. Portal stores your name, your ID and, unless you turn them off below, your play statistics, which Portal's admin can see. Your Microsoft sign-in never leaves this PC. When this is off, nothing about you is sent and friends see you as offline.")
            keywords: "portal account sign in out online friends service cloud"
            switchName: "portalAccountSwitch"
            checked: Together.enabled
            onFlipped: on => Together.enabled = on

            notes: SettingsNote {
                visible: text.length > 0
                busy: pane.step === "connecting"
                tone: pane.step === "failed" ? "warning" : pane.step === "signedIn" && Together.online ? "good" : "plain"
                text: pane.step === "noAccount" ? qsTr("Add a Minecraft account first, above.")
                    : pane.step === "connecting" ? qsTr("Signing in.")
                    : pane.step === "failed" && Together.accountStale ? qsTr("Your Minecraft sign-in expired. Sign in again and Portal reconnects.")
                    : pane.step === "failed" && Together.downForAll === "portal" ? qsTr("Portal's service is down for everyone right now. You'll be signed in again when it's back.")
                    : pane.step === "failed" && Together.downForAll === "minecraft" ? qsTr("Microsoft's sign-in is down for everyone right now. You'll be signed in when it's back.")
                    : pane.step === "failed" ? (Together.problem.length > 0 ? Together.problem : qsTr("Portal could not be reached."))
                    : pane.step === "signedIn" ? (Together.online ? qsTr("Signed in as %1.").arg(Together.name) : qsTr("Signed in as %1. Reconnecting, so friends see you as offline for now.").arg(Together.name))
                    : ""
                // One way out for each state, the same one Home and Friends offer. Trying Portal again cannot
                // help while the Minecraft sign-in itself has run out: that is signed in again instead.
                actionText: pane.step === "noAccount" ? qsTr("Add an account")
                          : pane.step !== "failed" ? ""
                          : Together.accountStale ? qsTr("Sign in again")
                          : Together.outdated ? qsTr("Check for updates")
                          : Together.downForAll.length > 0 ? qsTr("See status") : qsTr("Try again")
                onTriggered: {
                    if (pane.step === "noAccount") {
                        SettingsUi.openSection("accounts")
                        Accounts.beginSignIn("")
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
            present: Together.available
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
            present: Together.available
            label: qsTr("Sign in on the website with a code")
            description: qsTr("If you opened portallauncher.com yourself, on this PC or your phone, it shows a code. Type it here to sign that browser in to your account.")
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
            present: Together.available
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

    // Who sees your profile: one answer for all of it, and each part on its own for whoever wants to say more.
    SettingsGroup {
        id: seen
        title: qsTr("Your profile")

        readonly property var parts: [
            { key: "words", label: qsTr("Description"), note: qsTr("What you wrote about yourself.") },
            { key: "name", label: qsTr("Nickname and pronouns"), note: qsTr("Your Minecraft name always shows.") },
            { key: "place", label: qsTr("Location"), note: qsTr("As you typed it. Portal never looks up where you are.") },
            { key: "links", label: qsTr("Links"), note: qsTr("Your names on other sites.") },
            { key: "hours", label: qsTr("Hours of Minecraft"), counted: true, note: qsTr("How long you have played, year by year.") },
            { key: "stats", label: qsTr("Statistics"), counted: true, note: qsTr("What you did in the game, such as blocks mined and monsters killed.") },
            { key: "packs", label: qsTr("Packs you play"), counted: true, note: qsTr("Your most played ones. Only packs from Modrinth and CurseForge, never your own.") },
            { key: "guests", late: true, open: false, label: qsTr("Comments"), note: qsTr("Friends can comment on your profile, and you can delete any comment. Choose Only you to turn comments off.") },
            { key: "friends", label: qsTr("Friends"), note: qsTr("Who your friends are, and how many you have.") },
            { key: "followers", late: true, label: qsTr("Followers"), note: qsTr("Who follows you. How many you have always shows.") },
            { key: "following", late: true, label: qsTr("Following"), note: qsTr("Whether people you follow show you in their list of followers. Your profile never says who you follow.") },
            { key: "joined", label: qsTr("When you joined Minecraft and Portal"), note: qsTr("Friends see the day. Everyone else only sees the month.") }
        ]
        readonly property var who: People.mine.who || ({})
        readonly property bool ready: pane.on && People.mine.state === "ready"
        // Only friends can comment, so that part does not make "everyone" a mixture.
        readonly property var said: parts.map(part => who[part.key] || (part.late ? "nobody" : "friends"))
        readonly property string rest: said.find((a, i) => parts[i].open !== false && !parts[i].late) || "friends"
        // Hours and statistics have a row of their own. Shown to fewer people than the rest, they don't make it a mixture.
        readonly property string numbers: (who.hours || "friends") === (who.stats || "friends") ? who.stats || "friends" : "custom"
        readonly property var ranks: ({ nobody: 0, friends: 1, everyone: 2 })
        readonly property bool numbersLess: numbers !== "custom" && ranks[numbers] < ranks[rest]
        readonly property string all: said.every((a, i) => a === rest || numbersLess && ["hours", "stats"].includes(parts[i].key) || parts[i].late && (!who[parts[i].key] || parts[i].open === false && rest === "everyone" && a === "friends")) ? rest : "custom"
        // Somebody who wants to say it part by part, before the first part is different.
        property bool open: false
        readonly property bool each: open || all === "custom"

        function choose(keys, audience) {
            const next = {}
            for (const key of keys)
                next[key] = key === "guests" && audience === "everyone" ? "friends" : audience
            People.change({ who: next })
        }
        // Everyone is said in full before it is taken.
        function ask(keys, audience, about) {
            if (audience !== "everyone") {
                choose(keys, audience)
                return
            }
            everyoneDialog.keys = keys
            everyoneDialog.about = about
            everyoneDialog.open()
        }

        Component.onCompleted: if (Together.available && !People.mine.state) Qt.callLater(People.loadMine)

        SettingsChoiceRow {
            id: whoRow
            present: Together.available
            label: qsTr("Who sees your profile")
            answers: qsTr("profile privacy; make my profile private; hide my profile; who can see my hours")
            description: People.life.tell === true ? qsTr("Nobody can see your profile yet, only your names, badges, skins and capes. Choose who can, then press Show my profile.")
                       : seen.all === "everyone" ? (seen.numbersLess ? qsTr("Everyone with a Portal account can see your profile, except your statistics.") : qsTr("Everyone with a Portal account can see your whole profile."))
                       : seen.all === "friends" ? qsTr("Only your friends on Portal can see your profile. Your names, badges, skins and capes are always public.")
                       : seen.all === "nobody" ? qsTr("Only you can see your profile. Your names, badges, skins and capes are always public, and so is how many people follow you.")
                       : qsTr("Each part has its own setting below.")
            keywords: "profile privacy private public visibility audience friends only everyone hours statistics packs comments guest book location links badges"
            choiceName: "profileWho"
            dim: !seen.ready
            options: [
                { value: "everyone", label: qsTr("Everyone") },
                { value: "friends", label: qsTr("Friends only") },
                { value: "nobody", label: qsTr("Only you") },
                { value: "custom", label: qsTr("Custom") }
            ]
            value: seen.each ? "custom" : seen.all
            onPicked: v => {
                if (v === "custom") {
                    seen.open = true
                    return
                }
                if (v !== "everyone")
                    seen.open = false
                // Statistics that were made more private stay that way when more people see the rest.
                seen.ask(seen.parts.map(part => part.key).filter(key => !seen.numbersLess || v === "nobody" || !["hours", "stats"].includes(key)), v, qsTr("your whole profile"))
            }

            below: Column {
                visible: pane.on && People.life.tell === true
                width: parent ? parent.width : 0
                spacing: 8

                Button {
                    objectName: "profileTold"
                    // What was just chosen is with the account first.
                    enabled: seen.ready && People.mine.saving !== true
                    variant: "primary"
                    text: qsTr("Show my profile")
                    onClicked: People.toldWhoSees()
                }
            }
        }

        SettingsChoiceRow {
            id: numbersRow
            readonly property bool unkept: People.life.kept === false
            present: Together.available
            label: qsTr("Who sees your statistics")
            answers: qsTr("compare statistics; hide my statistics; hide my hours; show friends my stats")
            description: unkept ? qsTr("Only you: your play statistics are not kept with your account.")
                       : seen.numbers === "custom" ? qsTr("Your hours and your statistics have different settings below.")
                       : seen.numbers === "nobody" ? qsTr("Only you see your hours, blocks mined and other numbers. Friends can't compare with you.")
                       : qsTr("Your hours, blocks mined and other numbers. Friends can compare theirs with yours.")
            keywords: "statistics stats hours compare friends privacy private public everyone nobody hide"
            choiceName: "profileWhoStats"
            dim: !seen.ready || unkept
            options: [
                { value: "everyone", label: qsTr("Everyone") },
                { value: "friends", label: qsTr("Friends only") },
                { value: "nobody", label: qsTr("Only you") }
            ]
            value: seen.numbers
            onPicked: v => seen.ask(["hours", "stats"], v, qsTr("your statistics"))
        }

        Repeater {
            model: seen.parts

            SettingsSelectRow {
                id: partRow
                required property var modelData
                // Not kept with the account, nobody can see it, whoever was chosen.
                readonly property bool unkept: modelData.counted === true && People.life.kept === false
                present: Together.available && seen.each
                label: modelData.label
                // Each row is named for its part; a search finds them all under one name.
                searchName: qsTr("Who sees which part of your profile")
                description: unkept ? qsTr("Only you: your play statistics are not kept with your account.") : modelData.note || ""
                keywords: "profile privacy who sees"
                selectName: "profileWho-" + modelData.key
                selectWidth: 160
                dim: !seen.ready || unkept
                minimumHeight: 48
                options: (modelData.open === false ? [] : [{ value: "everyone", label: qsTr("Everyone") }]).concat([
                    { value: "friends", label: qsTr("Friends only") },
                    { value: "nobody", label: qsTr("Only you") }
                ])
                value: seen.who[modelData.key] || (modelData.late ? "nobody" : "friends")
                onPicked: v => {
                    seen.open = true
                    seen.ask([modelData.key], v, modelData.label)
                }
            }
        }

        SettingRow {
            present: Together.available
            label: qsTr("Names, skins and capes")
            description: qsTr("Everyone can always see your previous names, skins and capes. You can hide any previous name or skin in the wardrobe on your profile.")
            keywords: "previous old names skins capes history hide public private who sees namemc"
            dim: !seen.ready
            Button {
                objectName: "profileLooks"
                text: qsTr("Open your wardrobe")
                onClicked: pane.navigate("person", { id: "me", name: People.myName, place: "wardrobe" })
            }
        }
        SettingRow {
            present: Together.available
            label: qsTr("Preview your profile")
            description: qsTr("See what other people see.")
            keywords: "profile preview view as friend everyone"
            dim: !seen.ready
            Row {
                spacing: 8
                Button {
                    objectName: "profileAsFriend"
                    text: qsTr("As a friend")
                    onClicked: pane.navigate("person", { id: "me", name: People.myName, seenAs: "friend" })
                }
                Button {
                    objectName: "profileAsEveryone"
                    text: qsTr("As everyone")
                    onClicked: pane.navigate("person", { id: "me", name: People.myName, seenAs: "everyone" })
                }
            }
        }
        SettingRow {
            present: Together.available
            label: qsTr("Profile details")
            description: qsTr("Your name, description, location and links. You can also edit them on portallauncher.com.")
            keywords: "edit profile description bio location pronouns links about me"
            dim: !seen.ready
            Button {
                objectName: "profileEdit"
                iconName: "pencil"
                text: qsTr("Edit profile")
                onClicked: pane.navigate("person", { id: "me", name: People.myName, edit: true })
            }
        }
    }
    Dialog {
        id: everyoneDialog
        objectName: "everyoneDialog"
        property var keys: []
        property string about: ""

        title: qsTr("Show it to everyone?")
        subtitle: qsTr("%1: everyone with a Portal account will be able to see it, including people you don't know. You can change this back at any time, but people may already have seen it.").arg(about.charAt(0).toUpperCase() + about.slice(1))
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: everyoneDialog.close()
            },
            Button {
                objectName: "everyoneConfirm"
                variant: "primary"
                iconName: "globe"
                text: qsTr("Show to everyone")
                onClicked: {
                    if (everyoneDialog.keys.length > 1)
                        seen.open = false
                    seen.choose(everyoneDialog.keys, "everyone")
                    everyoneDialog.close()
                }
            }
        ]
    }

    SettingsGroup {
        title: qsTr("On your other PCs")

        SettingsToggleRow {
            present: Together.available
            label: qsTr("Sync my setup")
            answers: qsTr("sync settings between computers; new pc; restore my settings; cloud settings; does portal back up my worlds; get my instances back; my keys on another computer")
            description: qsTr("What you made here is there when you sign in on another PC: Portal's settings, Minecraft's keys, sound, language and chat, your skins, and the instances you play, as lists of what to download. That is the list, not your worlds. Folders, memory, Java and graphics stay with each PC.")
            keywords: "sync cloud settings another pc computer new restore backup account follow keys controls sound language chat skins instances"
            switchName: "portalKeepSettings"
            dim: !pane.on
            checked: Together.keepSettings
            onFlipped: on => Together.keepSettings = on

            notes: SettingsNote {
                objectName: "portalWardrobeNote"
                visible: pane.on && Together.keepSettings && (WardrobeFollow.full || WardrobeFollow.left > 0)
                tone: WardrobeFollow.full ? "warning" : "plain"
                text: WardrobeFollow.full ? qsTr("There is no room for more skins on your account. The ones that are there stay, and new ones are on this PC only.")
                                          : qsTr("The newest 500 skins and all your favorites go along. %n older skin(s) are on this PC only.", "", WardrobeFollow.left)
            }
        }

        SettingRow {
            present: Together.available
            id: packsRow

            property string chosen: ""
            readonly property var chosenInstance: chosen.length > 0 ? Library.byId(chosen) : null

            label: qsTr("Your instances on your account")
            answers: qsTr("move my modpack to another computer; same instance on laptop; copy pack to new pc")
            description: Together.keepSettings ? qsTr("Those you play are saved by themselves, up to 20 of them, at most once a day each. You can save any other here. It is the list, not your worlds: worlds, configs and files of your own stay on this PC.")
                                               : qsTr("Save an instance to your account and fetch it on another PC. It is the list, not your worlds: worlds, configs and files of your own stay on this PC.")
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

            notes: SettingsNote {
                objectName: "portalPacksFull"
                visible: Together.packsFull
                tone: "warning"
                text: qsTr("There is no room for more lists on your account. The ones that are there stay. Remove one you no longer need and the next can be saved.")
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
                                    else if (kept.modelData.device)
                                        parts.push(qsTr("from a PC with %1").arg(kept.modelData.device))
                                    return parts.join(", ")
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
                                text: qsTr("Install")
                                busy: Together.packBusy === kept.modelData.key
                                enabled: Together.packBusy.length === 0
                                tip: kept.leftOut > 6 ? qsTr("Not included: %1, and %n more", "", kept.leftOut - 6).arg(kept.modelData.left.slice(0, 6).join(", "))
                                   : kept.leftOut > 0 ? qsTr("Not included: %1").arg(kept.modelData.left.join(", ")) : ""
                                Accessible.name: qsTr("Install %1 on this PC").arg(kept.modelData.name)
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
                                tip: kept.here ? qsTr("Removes it from your account. The instance on this PC stays, and you can save it again.")
                                               : qsTr("Removes it from your account. It can only be saved again from the PC it came from.")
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
            present: Together.available
            label: qsTr("Who can send you friend requests")
            description: qsTr("If you choose Nobody, new requests are hidden and the people who send them aren't told. The requests show up if you change this back.")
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
            present: Together.available
            label: qsTr("Let friends see when I am online")
            answers: qsTr("appear offline; invisible; hide online status from friends")
            description: qsTr("Friends see that you are online, away, or playing. Off, you look offline to everyone and nobody can ask to join your world. What is shown about the game itself is under Sharing and privacy.")
            keywords: "presence online status invisible appear offline hide"
            switchName: "portalPresence"
            dim: !pane.on
            checked: Together.prefs.presence !== "nobody"
            onFlipped: on => Together.setPref("presence", on ? "friends" : "nobody")

            // The switch shows what it does: this is you in their list, as things are now.
            below: Column {
                visible: pane.on
                width: parent ? parent.width : 0
                spacing: 4

                Label {
                    text: qsTr("Your friends see")
                    role: "small"
                    color: Theme.textDim
                }
                PersonCard {
                    // The row around it is the switch, and is what is pressed.
                    opens: false
                    width: Math.min(implicitWidth, parent.width)
                    uuid: People.myId
                    name: Together.name
                    presence: Together.shown.state === "offline" ? "offline" : "online"
                    line: ({ playing: Together.shown.playing || "", away: qsTr("Away"), online: qsTr("Online") })[Together.shown.state] ?? qsTr("Offline")
                }
            }
        }

        SettingsToggleRow {
            present: Together.available && Chat.on
            label: qsTr("Messages from friends")
            answers: qsTr("turn off chat; stop messages; direct messages; who can message me")
            description: qsTr("Friends can write to you, here and on the website. Your messages are kept on this PC. Portal only holds one until the friend it's for gets it, for %Ln days at most.", "", Chat.keptDays)
            keywords: "messages chat dm write friends turn off mute talk"
            switchName: "portalMessages"
            dim: !pane.on || Chat.me === "muted"
            checked: Chat.me === "friends"
            onFlipped: on => Chat.setMe(on)
        }

        SettingsToggleRow {
            present: Together.available && Chat.on
            label: qsTr("Show my messages on the website")
            description: qsTr("While Portal is open on this PC, your account page on portallauncher.com can show them to you. Nobody else sees that page.")
            keywords: "messages chat website account page history"
            switchName: "portalMessagesWebsite"
            dim: !pane.on
            checked: Chat.showsPages
            onFlipped: on => Chat.showsPages = on
        }

        SettingRow {
            present: Together.available && Chat.kept > 0
            label: qsTr("Delete all messages on this PC")
            description: qsTr("Your friends keep their copies, and so do your other PCs.")
            keywords: "messages chat delete clear history remove"

            Button {
                objectName: "portalMessagesDelete"
                variant: "dangerQuiet"
                iconName: "trash-2"
                text: qsTr("Delete...")
                onClicked: messagesAsk.open()
            }
        }
        LazyDialog {
            id: messagesAsk
            dialog: Dialog {
                objectName: "portalMessagesDeleteDialog"
                title: qsTr("Delete all messages on this PC?")
                subtitle: qsTr("This can't be undone. Your friends keep their copies, and so do your other PCs.")
                actions: [
                    Button {
                        text: qsTr("Cancel")
                        onClicked: messagesAsk.close()
                    },
                    Button {
                        objectName: "portalMessagesDeleteConfirm"
                        variant: "danger"
                        iconName: "trash-2"
                        text: qsTr("Delete")
                        onClicked: {
                            messagesAsk.close()
                            Chat.clearAll()
                        }
                    }
                ]
            }
        }

        SettingRow {
            present: Together.available
            label: qsTr("Friends you have in Minecraft")
            description: qsTr("Minecraft 26.2 and newer have a friends list. This sends everyone on it one Portal friend request, from the account you're playing on now. Nothing changes in Minecraft, and Portal only reads the list this once.")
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
            present: Together.available && Together.blocked.length > 0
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
            present: Together.available
            label: qsTr("Who can join your worlds")
            answers: qsTr("let friends join my singleplayer world; stop friends joining; world hosting; open to lan")
            description: Together.audience === "off" ? qsTr("Nobody can join any of your worlds. Friends still see what you play.")
                       : Together.audience === "friends" ? qsTr("In worlds you keep going together, the friends in them can join without asking. In your other worlds friends ask, until you choose more for one on its card on the Friends page.")
                       : qsTr("Friends can ask to join, and you answer in Portal. If you say yes, it counts until you leave that world. The world isn't open until you let someone in. Each world can have its own choice, on its card on the Friends page.")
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
        title: qsTr("Play statistics")

        SettingsToggleRow {
            present: Together.available
            label: qsTr("Keep my play statistics")
            answers: qsTr("track playtime; statistics; how long did i play")
            description: qsTr("On by default with a Portal account. Saves each session to your account: when and how long, the pack and its mods, how long it took to start, the public servers you joined and the friends you played with, and Minecraft's own counts such as blocks mined and advancements earned. Never world names, seeds, coordinates or chat. The hours and numbers on your profile come from this, and Portal's admin can see it. Turning it off stops the recording, and Remove deletes what was saved.")
            keywords: "statistics stats playtime tracking hours sessions admin privacy opt out"
            switchName: "portalStats"
            dim: !pane.on
            checked: pane.on && Together.prefs.stats !== false
            onFlipped: on => Together.setPref("stats", on)

            notes: SettingsNote {
                visible: pane.on && Together.prefs.stats !== false
                text: qsTr("Sessions played offline are saved on this PC and sent later.")
            }
        }

        SettingRow {
            present: Together.available
            label: qsTr("Remove my statistics")
            description: qsTr("Deletes every session, all world and server counts, and what Help make Portal better sent. New data is still saved if the switches stay on.")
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
            description: qsTr("On unless you turn it off. Sends how often you use Portal's features, where in Discover you installed something, how often a search found nothing (never what you searched for), what kind of PC you have (system, memory and how much the game gets, processor cores, graphics brand, screens, Java, Portal's version and your country), when you first had an instance, pressed Play and got into a game, how each start of the game went, how long it took and what stopped it, the frame rate, how many mods there were, which pack it was while you keep play statistics, installs, updates, imports, sign-ins and joining friends that failed and why, whether the PC or Portal shut down while you played, whether a server's statistics were counted, how each session ended, and when a game crashes, when it was, what kind of crash it was, the Minecraft version and loader, the exit code, the mod that caused it and whether Fix it worked. Portal's admin can see it. Never files, logs or chat. This is separate from your play statistics. Turning it off stops the sending and deletes what was sent before.")
            keywords: "telemetry analytics usage data crash reports diagnostics features pc hardware privacy opt out"
            switchName: "portalHelp"
            dim: !pane.on
            checked: pane.on && Together.helpAnswer === "yes"
            onFlipped: on => {
                Together.helpTold() // what is sent is read right here
                Together.answerHelp(on, false) // the names have a switch and words of their own
            }

            notes: SettingsNote {
                visible: pane.on && (Together.helpWaiting || (Together.helpKnown && Together.helpAnswer.length === 0))
                actionText: Together.helpUntold ? qsTr("Keep it off") : ""
                actionName: "portalHelpKeepOff"
                onTriggered: {
                    Together.helpTold()
                    Together.answerHelp(false, false)
                }
                text: Together.helpUntold
                    ? qsTr("This turns on once the message about it has been on your screen. Nothing has been sent yet.")
                    : !Together.helpWaiting
                    ? qsTr("You haven't chosen yet, so none of this is sent.")
                    : Together.helpAnswer === "yes"
                    ? (Together.online ? qsTr("This couldn't be saved to your account yet. Portal will try again, and nothing is sent before then.")
                                       : qsTr("This will be saved to your account when you're connected. Nothing is sent before then."))
                    : (Together.online ? qsTr("This couldn't be saved to your account yet. Portal will try again. This PC has already stopped sending.")
                                       : qsTr("This will be saved to your account when you're connected. This PC has already stopped sending."))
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
                text: qsTr("You haven't chosen yet, so no names are sent.")
            }
        }
    }

    SettingsGroup {
        title: qsTr("What Portal stores about you")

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
                text: Together.heldState === "known" ? qsTr("Check again") : qsTr("Show")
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
        subtitle: qsTr("This deletes every session, all world and server counts, and what Help make Portal better sent from your account. This can't be undone. Your worlds and the play time shown on this PC stay.")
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
        title: qsTr("Your data")

        SettingRow {
            present: Together.available
            label: qsTr("Download everything")
            answers: qsTr("get my data; export my account; copy of what portal knows about me")
            description: qsTr("Saves one file with everything Portal keeps about you to your Downloads folder. It is the same file the website gives you.")
            keywords: "download export data gdpr copy backup account json"
            dim: !pane.on

            Button {
                objectName: "portalDownload"
                enabled: pane.on
                busy: Together.copying
                iconName: "download"
                text: qsTr("Download")
                Accessible.name: qsTr("Download everything")
                onClicked: Together.downloadEverything()
            }
        }

        SettingRow {
            present: Together.available
            label: qsTr("Delete your Portal account")
            description: qsTr("Deletes your profile, statistics and everything else Portal stores for you. You disappear from your friends' lists. Reports that are still open are kept until they're decided. Your Minecraft account and everything on this PC stay.")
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
