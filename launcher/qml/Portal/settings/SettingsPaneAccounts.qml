import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Accounts")
    intro: qsTr("Who you play as, and who your friends see.")

    readonly property bool waiting: Accounts.signInState === "waiting"
    readonly property bool failed: Accounts.signInState === "failed"
    // Microsoft has answered: there is a code to enter.
    readonly property bool hasCode: waiting && Accounts.signInCode.length > 0
    // "microsoft.com/link", for saying where the code goes.
    readonly property string signInPlace: Accounts.signInUrl.replace(/^https?:\/\/(www\.)?/, "").replace(/\/$/, "")
    readonly property var player: Accounts.active

    // Who plays, before the list of accounts.
    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Plays as")
            value: pane.player ? pane.player.name : ""
            detail: !pane.player ? "" : pane.player.status === "expired" ? qsTr("Sign-in expired") : qsTr("%1 account").arg(pane.player.kind)
            valueColor: pane.player && pane.player.status === "expired" ? Theme.warning : Theme.text
            art: Image {
                visible: pane.player !== null && String(pane.player.head ?? "").length > 0
                width: 36
                height: 36
                source: pane.player ? (pane.player.head ?? "") : ""
                sourceSize: Qt.size(36, 36)
                smooth: false
                fillMode: Image.PreserveAspectFit
            }
        }
        SettingsFact {
            label: qsTr("Accounts")
            value: String(Accounts.count)
            detail: Accounts.count === 1 ? qsTr("on this PC") : qsTr("on this PC; instances can pick one")
        }
        SettingsFact {
            label: qsTr("Modrinth")
            display: false
            value: Accounts.modrinthSignedIn ? Accounts.modrinthName : qsTr("Not signed in")
            valueColor: Accounts.modrinthSignedIn ? Theme.text : Theme.textMuted
            detail: Accounts.modrinthSignedIn ? qsTr("Friends and shared packs") : qsTr("Needed for friends and sharing")
        }
    }

    SettingsGroup {
        title: qsTr("Minecraft")
        caption: qsTr("The default account is the one every instance starts with, unless that instance picks another.")

        Repeater {
            model: Accounts.all

            SettingRow {
                id: accountRow

                required property var modelData
                required property int index

                readonly property bool expired: modelData.status === "expired"
                readonly property bool renewing: pane.waiting && Accounts.signInAccount === modelData.accountId

                label: modelData.name
                description: renewing ? qsTr("Signing in again. The code is just below.")
                           : modelData.checking ? qsTr("Checking the sign-in with Microsoft.")
                           : expired ? qsTr("Microsoft wants you to sign in again before you can play with this account.")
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
                    tip: qsTr("Forget this account on this PC")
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
                    showTip: !accountMenu.visible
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

        SettingRow {
            present: Accounts.count > 0
            label: qsTr("Ask who is playing at every start")
            description: Accounts.hasDefault ? qsTr("Off, a game starts with the default account unless its instance picks another.")
                                             : qsTr("No account is the default. Portal asks which one to use each time a game starts.")
            keywords: "no default account ask every time choose which profile start none"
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
            iconName: "user-round-plus"

            Button {
                objectName: "addAccountButton"
                variant: Accounts.count === 0 ? "primary" : "secondary"
                enabled: !pane.waiting
                iconName: "plus"
                text: qsTr("Add account")
                onClicked: Accounts.beginSignIn("")
            }

            notes: SettingsNote {
                visible: Accounts.count === 0 && Accounts.signInState === "idle"
                tone: "warning"
                text: qsTr("You need an account that owns Minecraft before you can play.")
            }
        }

        // The sign-in itself, while one is going on: first the wait for Microsoft's
        // code, then the code and where it goes, or what went wrong.
        SettingRow {
            id: signInRow
            objectName: "signInRow"
            present: pane.waiting || pane.failed
            label: pane.failed ? qsTr("Signing in did not work")
                 : pane.hasCode ? qsTr("Enter this code on Microsoft's page")
                 : qsTr("Asking Microsoft for a sign-in code")
            description: pane.failed ? Accounts.signInError
                       : pane.hasCode ? qsTr("Your browser opened %1 with the code filled in. Sign in there with the Microsoft account that owns Minecraft, and this page updates by itself.").arg(pane.signInPlace)
                       : qsTr("This only takes a moment.")
            keywords: "account microsoft sign in code device login"
            iconName: pane.failed ? "circle-alert" : "key-round"

            Button {
                visible: pane.failed
                objectName: "signInRetry"
                text: qsTr("Try again")
                onClicked: Accounts.beginSignIn(Accounts.signInAccount)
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
                text: pane.hasCode ? qsTr("Waiting for you to finish in your browser.") : qsTr("Waiting for Microsoft.")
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
    }

    SettingsGroup {
        title: qsTr("Offline")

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
            description: qsTr("A name with no sign-in behind it, for playing alone, on a LAN, or on a test server that does not check accounts. It cannot join ordinary servers.")
            keywords: "offline account name lan cracked test local username"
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
    }

    SettingsGroup {
        title: qsTr("Modrinth")
        caption: qsTr("Used for friends and for sharing packs. It is separate from your Minecraft account.")

        SettingRow {
            id: modrinthRow
            label: Accounts.modrinthSignedIn ? Accounts.modrinthName : qsTr("Not signed in")
            description: Accounts.modrinthSigningIn ? qsTr("Waiting for you to finish signing in in your browser.")
                       : Accounts.modrinthSignedIn ? qsTr("Friends see you under this name.")
                       : qsTr("Sign in to see friends, join their packs and share your own. Your friends can use any launcher that speaks Modrinth.")
            keywords: "modrinth friends sharing account sign in sign out log out"

            lead: Avatar {
                name: Accounts.modrinthSignedIn ? Accounts.modrinthName : "?"
                size: 36
            }

            Button {
                objectName: "modrinthButton"
                visible: !Accounts.modrinthSigningIn
                variant: Accounts.modrinthSignedIn ? "ghost" : "secondary"
                size: Accounts.modrinthSignedIn ? "sm" : "md"
                text: Accounts.modrinthSignedIn ? qsTr("Sign out") : qsTr("Sign in with Modrinth")
                onClicked: Accounts.modrinthSignedIn ? Accounts.modrinthSignOut() : Accounts.modrinthSignIn()
            }
            Button {
                visible: Accounts.modrinthSigningIn
                text: qsTr("Cancel")
                onClicked: Accounts.modrinthCancelSignIn()
            }
        }
    
        SettingsTextRow {
            label: qsTr("Sign in with a token")
            description: qsTr("A personal access token made on Modrinth's site, for when the browser sign-in cannot be used. Emptying the field signs you out.")
            keywords: "modrinth token pat personal access api key"
            store: SettingsUi.more
            settingKey: "modrinthToken"
            secret: true
            mono: true
            fieldWidth: 250
            placeholder: qsTr("No token")
        }
    }
}
