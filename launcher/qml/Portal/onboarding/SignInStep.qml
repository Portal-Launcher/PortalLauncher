import QtQuick
import Portal
import Portal.Backend
import "Units.js" as Units

// Microsoft sign-in. One button starts it; the card follows the device-code
// flow through waiting, success and failure. Later is always allowed.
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
    bodyNatural: card.height + 16 + later.height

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

    component Fact: Row {
        id: fact

        property string iconName
        property string title
        property string detail
        property bool on: false

        spacing: 12

        Rectangle {
            width: 32
            height: 32
            radius: 8
            color: fact.on ? Theme.accentWash : Theme.raised

            Icon {
                anchors.centerIn: parent
                name: fact.iconName
                size: 15
                color: fact.on ? Theme.accentText : Theme.textDim
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1

            Label {
                text: fact.title
                role: "strong"
                color: fact.on ? Theme.text : Theme.textMuted
            }
            Label {
                text: fact.detail
                role: "small"
                color: Theme.textDim
            }
        }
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

    Panel {
        id: card
        width: parent.width
        height: Math.max(left.need, right.need) + 52
        radius: Theme.radiusXl

        readonly property real split: Math.round(width * 0.58)

        Rectangle {
            x: card.split
            y: 1
            width: 1
            height: parent.height - 2
            color: Theme.line
        }

        // Left: where the sign-in is.
        Item {
            id: left
            x: 28
            y: 26
            width: card.split - 56
            height: parent.height - 52

            readonly property real need: Math.max(
                idleColumn.height + 34,
                codePlate.y + codePlate.height + 18 + waitRow.height,
                doneTop.height + 14 + doneFoot.height,
                failTop.height + 14 + failFoot.height)

            Phase {
                current: step.phase === "idle" || step.phase === "opening"

                Column {
                    id: idleColumn
                    width: parent.width
                    spacing: 16

                    Label {
                        width: parent.width
                        text: step.phase === "opening" ? qsTr("Opening your browser") : qsTr("What happens when you sign in")
                        role: "heading"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Column {
                        width: parent.width
                        spacing: 11

                        Repeater {
                            model: [
                                { icon: "external-link", text: qsTr("Your browser opens Microsoft's sign-in page.") },
                                { icon: "copy", text: qsTr("You enter a short code that Portal shows you here.") },
                                { icon: "check", text: qsTr("Portal picks up your player name and skin, and you are in.") }
                            ]

                            Item {
                                id: beat
                                required property var modelData
                                width: parent.width
                                height: beatText.height

                                Icon {
                                    y: Math.round((beatText.font.pixelSize * 1.3 - height) / 2)
                                    name: beat.modelData.icon
                                    size: 15
                                    color: Theme.textDim
                                }
                                Label {
                                    id: beatText
                                    x: 27
                                    width: parent.width - 27
                                    text: beat.modelData.text
                                    color: Theme.textMuted
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                }
                            }
                        }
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
                    text: step.phase === "checking" ? qsTr("Checking your account") : qsTr("Enter this code at %1").arg(Setup.verifyUrl)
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
                            text: step.phase === "checking" ? qsTr("Making sure Minecraft is on this account")
                                : qsTr("Waiting for you in the browser. The code is good for %1.").arg(Units.clock(Setup.codeSecondsLeft))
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
                                name: "circle-check"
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
                    height: 44

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Button {
                        x: -10
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: 1
                        variant: "ghost"
                        size: "sm"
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
                    height: Math.max(failTile.height, failColumn.height)

                    Rectangle {
                        id: failTile
                        width: 44
                        height: 44
                        radius: 12
                        color: Theme.alpha(Theme.danger, 0.14)

                        Icon {
                            anchors.centerIn: parent
                            name: "circle-alert"
                            size: 20
                            color: Theme.danger
                        }
                    }
                    Column {
                        id: failColumn
                        anchors.left: failTile.right
                        anchors.leftMargin: 16
                        anchors.right: parent.right
                        spacing: 5

                        Label {
                            width: parent.width
                            text: qsTr("Sign-in did not finish")
                            role: "heading"
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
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

        // Right: what an account is for, or the phone shortcut while waiting.
        Item {
            id: right
            x: card.split + 28
            y: 26
            width: card.width - card.split - 56
            height: parent.height - 52

            readonly property real need: Math.max(facts.height, qrPlate.height)

            Phase {
                current: step.phase !== "waiting" && step.phase !== "checking"

                Column {
                    id: facts
                    width: parent.width
                    spacing: step.compact ? 10 : 14

                    Label {
                        width: parent.width
                        text: step.phase === "done" ? qsTr("Ready to use") : qsTr("Needs an account")
                        role: "strong"
                        color: Theme.textMuted
                    }
                    Fact {
                        iconName: "play"
                        title: qsTr("Playing")
                        detail: qsTr("Starting the game, joining servers")
                        on: step.phase === "done"
                    }
                    Fact {
                        iconName: "shirt"
                        title: qsTr("Wardrobe")
                        detail: qsTr("Your skins and capes")
                        on: step.phase === "done"
                    }
                    Fact {
                        iconName: "users"
                        title: qsTr("Friends")
                        detail: qsTr("Who is online, shared packs")
                        on: step.phase === "done"
                    }
                }
            }

            Phase {
                current: step.phase === "waiting" || step.phase === "checking"

                Rectangle {
                    id: qrPlate
                    width: qr.width + 16
                    height: qr.height + 16
                    radius: 10
                    color: "#ffffff"

                    Canvas {
                        id: qr

                        readonly property var rows: Setup.signInQr
                        readonly property int module: step.compact ? 4 : 5

                        anchors.centerIn: parent
                        width: Math.max(1, rows.length) * module
                        height: width
                        onRowsChanged: requestPaint()
                        onModuleChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.fillStyle = "#ffffff"
                            ctx.fillRect(0, 0, width, height)
                            ctx.fillStyle = "#000000"
                            for (let y = 0; y < rows.length; y++) {
                                for (let x = 0; x < rows[y].length; x++) {
                                    if (rows[y].charAt(x) === "1")
                                        ctx.fillRect(x * module, y * module, module, module)
                                }
                            }
                        }

                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("QR code that opens the sign-in page with the code filled in")
                    }
                }
                Column {
                    anchors.left: qrPlate.right
                    anchors.leftMargin: 16
                    anchors.right: parent.right
                    anchors.verticalCenter: qrPlate.verticalCenter
                    spacing: 5

                    Label {
                        width: parent.width
                        text: qsTr("Or use your phone")
                        role: "strong"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        width: parent.width
                        text: qsTr("Scan this and approve the sign-in there. The code is already filled in.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
            }
        }
    }

    // Always something here, so the block stays whole and centered in every phase.
    Row {
        id: later
        anchors.top: card.bottom
        anchors.topMargin: 16
        width: parent.width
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
                : qsTr("Later is fine. Installing, mods and settings all work without an account; only the three things above wait for it.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}
