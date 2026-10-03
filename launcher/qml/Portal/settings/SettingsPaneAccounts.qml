import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Accounts")
    intro: qsTr("Who you play as, and who your friends see.")
    legacyPage: "accounts"
    legacyLabel: qsTr("Offline and other accounts")

    readonly property bool waiting: Accounts.signInState === "waiting"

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
                description: renewing ? qsTr("Waiting for you to finish signing in in your browser.")
                           : expired ? qsTr("Microsoft wants you to sign in again before you can play with this account.")
                           : qsTr("%1 account").arg(modelData.kind)
                keywords: "account microsoft minecraft sign in out default " + modelData.kind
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
            }
        }

        SettingRow {
            label: Accounts.count === 0 ? qsTr("Add your Minecraft account") : qsTr("Add another account")
            description: qsTr("Portal opens Microsoft's sign-in page in your browser. Your password goes to Microsoft and never passes through Portal.")
            keywords: "account microsoft add sign in login new"
            iconName: "user-round-plus"

            Button {
                objectName: "addAccountButton"
                visible: !(pane.waiting && Accounts.signInAccount.length === 0)
                variant: Accounts.count === 0 ? "primary" : "secondary"
                enabled: !pane.waiting
                iconName: "plus"
                text: qsTr("Add account")
                onClicked: Accounts.beginSignIn("")
            }
            Button {
                visible: pane.waiting && Accounts.signInAccount.length === 0
                text: qsTr("Cancel")
                onClicked: Accounts.cancelSignIn()
            }

            notes: [
                SettingsNote {
                    visible: pane.waiting && Accounts.signInAccount.length === 0
                    busy: true
                    text: qsTr("Waiting for you to finish signing in in your browser. This page updates by itself.")
                },
                SettingsNote {
                    visible: Accounts.count === 0 && !pane.waiting
                    tone: "warning"
                    text: qsTr("You need an account that owns Minecraft before you can play.")
                }
            ]
        }
    }

    SettingsGroup {
        title: qsTr("Modrinth")
        caption: qsTr("Used for friends and for sharing packs. It is separate from your Minecraft account.")

        SettingRow {
            id: modrinthRow
            label: Friends.signedIn ? Friends.me.name : qsTr("Not signed in")
            description: Friends.signedIn ? qsTr("Friends see you under this name.") : qsTr("Sign in to see friends, join their packs and share your own. Your friends can use any launcher that speaks Modrinth.")
            keywords: "modrinth friends sharing account sign in out"

            lead: Avatar {
                name: Friends.signedIn ? Friends.me.name : "?"
                image: Friends.signedIn ? Friends.me.avatar : ""
                size: 36
            }

            Button {
                objectName: "modrinthButton"
                variant: Friends.signedIn ? "ghost" : "secondary"
                size: Friends.signedIn ? "sm" : "md"
                busy: Friends.signingIn
                text: Friends.signedIn ? qsTr("Sign out") : qsTr("Sign in with Modrinth")
                onClicked: Friends.signedIn ? Friends.signOut() : Friends.signIn()
            }
        }
    }
}
