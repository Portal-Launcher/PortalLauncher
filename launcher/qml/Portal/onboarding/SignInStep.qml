import QtQuick
import Portal
import Portal.Backend

// Microsoft sign-in. One button starts it; the card follows the device-code
// flow through waiting, success and failure. Later is always allowed. The
// sign-in itself is the one the account button in the sidebar runs.
SetupStep {
    id: step

    readonly property string phase: Setup.signInState
    readonly property bool busy: phase === "opening" || phase === "waiting" || phase === "checking"

    title: qsTr("Sign in")
    lead: qsTr("Minecraft belongs to your Microsoft account. You sign in on Microsoft's own page, so Portal never sees your password.")
    primaryLabel: phase === "done" ? qsTr("Continue") : phase === "failed" ? qsTr("Try again") : qsTr("Sign in with Microsoft")
    primaryIcon: phase === "done" ? "" : phase === "failed" ? "rotate-ccw" : "log-in"
    primaryShown: !busy
    secondaryLabel: phase === "done" ? "" : qsTr("I'll do this later")
    // The card is as tall as its tallest phase needs, so it does not change
    // size while the sign-in moves along; the note under it always has its room.
    bodyNatural: card.height + 16 + (portalChoice.visible ? portalChoice.height : later.height)

    function primary() {
        if (phase === "done")
            host.next()
        else if (!busy)
            Setup.signIn()
    }

    function secondary() {
        if (busy)
            Setup.cancelSignIn()
        host.next()
    }

    component Phase: Item {
        property bool current: false

        anchors.fill: parent
        opacity: current ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    // One column as wide as the sentence above it. What waits for an account is said once, in
    // the note under the card; a second column listing it again as icon tiles said nothing new.
    Panel {
        id: card
        width: Math.min(parent.width, 660)
        height: left.need + 52
        radius: Theme.radiusXl

        Item {
            id: left
            x: 28
            y: 26
            width: card.width - 56
            height: parent.height - 52

            readonly property real need: Math.max(
                idleColumn.height + 34,
                codePlate.y + codePlate.height + 18 + waitRow.height,
                doneTop.height + 24 + doneFoot.height,
                failTop.height + 14 + failFoot.height)

            Phase {
                current: step.phase === "idle" || step.phase === "opening"

                Column {
                    id: idleColumn
                    width: parent.width
                    spacing: 16

                    Label {
                        width: parent.width
                        text: step.phase === "opening" ? qsTr("Asking Microsoft for a code") : qsTr("A short code, typed into Microsoft's page")
                        role: "heading"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    // Said as it happens, in one go: three icon bullets for three steps read as a brochure.
                    Label {
                        width: parent.width
                        // Started from Steam's controller interface, a browser on this screen is hard to work
                        // with a pad; a phone is the easy way.
                        text: Pad.bigScreen ? qsTr("The code shows here. Type it in on Microsoft's page from your phone or any computer. Once it is in, your player name and skin come across and this card says who you are.")
                            : qsTr("Your browser opens the page and the code shows here, ready to copy. Once it is in, your player name and skin come across and this card says who you are.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
                Row {
                    anchors.bottom: parent.bottom
                    spacing: 10
                    visible: step.phase === "opening"

                    Spinner {
                        size: 16
                        running: parent.visible
                    }
                    Label {
                        text: qsTr("One moment")
                        color: Theme.textMuted
                    }
                }
            }

            Phase {
                current: step.phase === "waiting" || step.phase === "checking"

                Label {
                    id: codeTitle
                    width: parent.width
                    text: Pad.bigScreen ? qsTr("Enter this code at %1 on your phone or a computer").arg(Setup.verifyUrl) : qsTr("Enter this code at %1").arg(Setup.verifyUrl)
                    role: "heading"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }

                Rectangle {
                    id: codePlate
                    objectName: "deviceCode"
                    y: codeTitle.height + 14
                    width: codeText.implicitWidth + 44
                    height: step.compact ? 64 : 76
                    radius: Theme.radiusLg
                    color: plateHover.hovered ? Theme.raised : Theme.sunken
                    border.width: 1
                    border.color: Setup.codeCopied ? Theme.accentLine : Theme.line

                    activeFocusOnTab: true
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            Setup.copyCode()
                            event.accepted = true
                        }
                    }

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Sign-in code %1. Activate to copy.").arg(Setup.deviceCode)
                    Accessible.focusable: true
                    Accessible.onPressAction: Setup.copyCode()

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    HoverHandler {
                        id: plateHover
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: Setup.copyCode()
                    }
                    FocusRing {
                        visible: codePlate.activeFocus
                        ringRadius: Theme.radiusLg
                    }

                    // The one hand-set size in setup: this has to be read from
                    // across the desk and typed into another window.
                    Text {
                        id: codeText
                        anchors.centerIn: parent
                        text: Setup.deviceCode
                        color: Theme.text
                        font.family: Theme.fontMono
                        font.pixelSize: step.compact ? 34 : 40
                        font.weight: Font.Medium
                        font.letterSpacing: 5
                        textFormat: Text.PlainText
                    }
                }

                Button {
                    objectName: "copyCode"
                    anchors.left: codePlate.right
                    anchors.leftMargin: 12
                    anchors.verticalCenter: codePlate.verticalCenter
                    iconName: Setup.codeCopied ? "check" : "copy"
                    text: Setup.codeCopied ? qsTr("Copied") : qsTr("Copy")
                    onClicked: Setup.copyCode()
                }

                // Wraps under the label when the card is narrow.
                Flow {
                    id: waitRow
                    anchors.bottom: parent.bottom
                    width: parent.width
                    spacing: 10

                    Row {
                        spacing: 10

                        Spinner {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 16
                            running: step.busy && parent.visible
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: Pad.bigScreen ? qsTr("Waiting for you to sign in.") : qsTr("Waiting for you in the browser.")
                            color: Theme.textMuted
                        }
                    }
                    Button {
                        visible: step.phase === "waiting"
                        variant: "ghost"
                        size: "sm"
                        iconName: "external-link"
                        text: qsTr("Open the page again")
                        onClicked: Setup.openVerifyPage()
                    }
                }
            }

            // Done and failed share one build: what happened at the top, lined up
            // with the column beside it, and a footer under a hairline.
            Phase {
                current: step.phase === "done"

                Item {
                    id: doneTop
                    width: parent.width
                    height: face.height

                    Avatar {
                        id: face
                        size: step.compact ? 64 : 76
                        name: Setup.account ? Setup.account.name : ""
                        image: Setup.account ? Setup.account.face : ""
                    }
                    Column {
                        anchors.left: face.right
                        anchors.leftMargin: 18
                        anchors.right: parent.right
                        anchors.verticalCenter: face.verticalCenter
                        spacing: 4

                        Label {
                            width: parent.width
                            text: Setup.account ? Setup.account.name : ""
                            role: "heading"
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                        Row {
                            width: parent.width
                            spacing: 6

                            Icon {
                                y: 2
                                name: "check"
                                size: 14
                                color: Theme.positive
                            }
                            Label {
                                width: parent.width - 20
                                text: qsTr("Signed in with Microsoft. Minecraft: Java Edition is on this account.")
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
                    }
                }
                Item {
                    id: doneFoot
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: useOther.height + 21

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Button {
                        id: useOther
                        anchors.bottom: parent.bottom
                        text: qsTr("Use a different account")
                        onClicked: Setup.signOut()
                    }
                }
            }

            Phase {
                current: step.phase === "failed"

                Item {
                    id: failTop
                    width: parent.width
                    height: failColumn.height

                    Column {
                        id: failColumn
                        width: parent.width
                        spacing: 5

                        Row {
                            width: parent.width
                            spacing: 9

                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "circle-alert"
                                size: 18
                                color: Theme.danger
                            }
                            Label {
                                width: parent.width - 27
                                text: qsTr("Sign-in did not finish")
                                role: "heading"
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
                        Label {
                            width: parent.width
                            text: Setup.signInError
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.35
                        }
                    }
                }
                Item {
                    id: failFoot
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: Math.max(44, failNote.height + 24)

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Label {
                        id: failNote
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: 1
                        width: parent.width
                        text: qsTr("Nothing was saved. Try again gets you a fresh code.")
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }
    }

    // Signed in: the Portal account comes with the Minecraft account. Said here, with the switch that turns it off.
    Panel {
        id: portalChoice
        objectName: "setupPortalChoice"
        visible: step.phase === "done" && Together.available
        anchors.top: card.bottom
        anchors.topMargin: 16
        width: card.width
        height: choiceWords.height + 44
        radius: Theme.radiusXl
        // Asked here, so the one-time note after setup does not ask again.
        onVisibleChanged: if (visible) Together.mentioned()

        Column {
            id: choiceWords
            x: 28
            y: 22
            width: parent.width - 56 - choiceSwitch.width - 20
            spacing: 4

            Label {
                width: parent.width
                text: qsTr("Friends on Portal")
                role: "strong"
            }
            Label {
                width: parent.width
                text: qsTr("Your Portal account is this Minecraft account, with nothing more to make. Friends add you by your Minecraft name, see what you play and join your worlds.")
                color: Theme.text
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            // What it costs, apart from what it gives, so neither hides in the other.
            Label {
                width: parent.width
                topPadding: 4
                text: qsTr("Portal's service knows your Minecraft name and ID and keeps your play statistics, which you and Portal's admin can see; turn them off any time in Settings. Your Microsoft sign-in stays on this PC. Switch the account off and nothing is sent.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
        Switch {
            id: choiceSwitch
            objectName: "setupPortalSwitch"
            anchors.right: parent.right
            anchors.rightMargin: 28
            anchors.verticalCenter: parent.verticalCenter
            checked: Together.enabled
            Accessible.name: qsTr("Friends on Portal")
            onToggled: {
                Together.enabled = checked
                checked = Qt.binding(() => Together.enabled)
            }
        }
    }

    // Always something here, so the block stays whole and centered in every phase.
    Row {
        id: later
        visible: !portalChoice.visible
        anchors.top: card.bottom
        anchors.topMargin: 16
        width: card.width
        spacing: 8

        Icon {
            y: 1
            name: "info"
            size: 14
            color: Theme.textDim
        }
        Label {
            width: parent.width - 22
            text: step.phase === "done" ? qsTr("More accounts can be added later from the account button in the sidebar.")
                : step.busy ? qsTr("Changed your mind? I'll do this later cancels the sign-in and carries on.")
                : qsTr("Later is fine. Creating instances, installing mods and every setting work without an account; only playing and the wardrobe wait for it.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}
