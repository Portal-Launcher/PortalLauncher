import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// For someone whose instances and accounts are already here: one screen that
// says what changed, offers the appearance choice, and gets out of the way.
SetupStep {
    id: step

    property bool changing: false
    // Whether the account has an answer is known once it is signed in; shown once, the choice stays to be changed.
    property bool asks: false
    readonly property bool unanswered: Together.available && Together.enabled && Together.state !== "connecting" && Together.helpKnown && Together.helpAnswer.length === 0
    onUnansweredChanged: if (unanswered) asks = true
    // An account that signed in while this was up may have said no before: that stays, and the tick shows it.
    readonly property bool saidNo: Together.helpAnswer === "no"
    onSaidNoChanged: if (saidNo) agree.checked = false
    Component.onCompleted: asks = unanswered

    bare: true
    footer: false

    function primary() {
        host.leave(false)
    }

    // SetupFlow.leave calls it, whichever way this screen is left.
    function keep() {
        if (!asks)
            return
        const on = agree.checked // read before anything is told: what changes in Together must have no say in it
        Together.helpTold()
        if (Together.helpAnswer !== (on ? "yes" : "no"))
            Together.answerHelp(on, on) // the words name the hardware
    }

    readonly property real textLeft: Math.round(Math.max(host.portal.centerX + host.portal.frameWidth / 2 + 48, width * 0.47))

    readonly property var keepClear: [Qt.rect(block.x - 16, block.y - 12, block.width + 130, block.height + 24)]

    Column {
        id: block
        x: step.textLeft
        width: Math.min(500, parent.width - x - 40)
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 8

        Label {
            width: parent.width
            text: qsTr("Welcome to the new Portal")
            role: step.compact ? "display" : "hero"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 0.82
        }
        Item {
            width: 1
            height: step.compact ? 10 : 16
        }

        Repeater {
            model: [
                { icon: "check", text: qsTr("Everything you had is here: %1 and %2, untouched.")
                    .arg(qsTr("%Ln instances", "", Setup.existing.instances))
                    .arg(qsTr("%Ln accounts", "", Setup.existing.accounts)) },
                { icon: "layout-grid", text: qsTr("The library, instance pages and settings are new. Starting the game works the same as before.") }
            ]

            Row {
                id: line
                required property var modelData
                width: parent.width
                height: Math.max(30, lineText.height + 10)
                spacing: 12

                Icon {
                    y: 2
                    name: line.modelData.icon
                    size: 16
                    color: Theme.textMuted
                }
                Label {
                    id: lineText
                    width: parent.width - 28
                    text: line.modelData.text
                    role: "title"
                    font.weight: Font.Normal
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
        }

        Item {
            width: 1
            height: step.compact ? 8 : 14
        }

        // Keep the look that came over from the old settings, or change it here.
        Panel {
            width: parent.width
            height: step.changing ? looks.height + 66 : 50
            clip: true

            Behavior on height {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }

            Rectangle {
                x: 14
                y: 15
                width: 20
                height: 20
                radius: 6
                color: Theme.accent
            }
            Label {
                x: 46
                y: 25 - height / 2
                width: parent.width - x - keep.width - 24
                text: qsTr("Your appearance settings were kept: %1.").arg(Theme.dark ? qsTr("dark") : qsTr("light"))
                color: Theme.textMuted
            }
            Button {
                id: keep
                objectName: "changeLooks"
                anchors.right: parent.right
                anchors.rightMargin: 9
                y: 11
                variant: "ghost"
                size: "sm"
                text: step.changing ? qsTr("Done") : qsTr("Change")
                onClicked: step.changing = !step.changing
            }
            SetupAppearanceChoices {
                id: looks
                x: 14
                y: 58
                spacing: 14
                visible: step.changing || parent.height > 52
                enabled: step.changing
            }
        }

        Item {
            visible: step.asks
            width: 1
            height: 10
        }

        // Somebody without an answer yet: on unless they take the tick away, and nothing is sent before they go on.
        Panel {
            visible: step.asks
            width: parent.width
            height: askWords.height + 28

            Column {
                id: askWords
                x: 14
                y: 14
                width: parent.width - 28
                spacing: 4

                CheckBox {
                    id: agree
                    objectName: "returningHelp"
                    width: Math.min(implicitWidth, parent.width)
                    checked: true
                    text: qsTr("Help make Portal better")
                    onToggled: if (!checked) step.keep() // kept at once: closing the window here does not lose a no
                }
                Label {
                    x: 27
                    width: parent.width - x
                    text: qsTr("Sends which features you use, what kind of PC you have with the names of its processor and graphics card, how your games run and what goes wrong, so problems can be found and fixed. Never your files, logs or chat. It is saved with your Portal account, and you can change your mind any time in Settings.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
                Button {
                    x: 27
                    objectName: "returningHelpMore"
                    size: "sm"
                    text: qsTr("See exactly what is sent")
                    trailingIconName: "external-link"
                    onClicked: App.openExternal("https://portallauncher.com/help/what-is-sent")
                }
            }
        }

        Item {
            visible: options.visible
            width: 1
            height: 10
        }
        OptionsOffer {
            id: options
        }
        Label {
            visible: Together.otherPacks.length > 0
            width: parent.width
            topPadding: 10
            text: qsTr("%n instance(s) from your other PCs wait in your library, under On your account.", "", Together.otherPacks.length)
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }

        Item {
            width: 1
            height: step.compact ? 16 : 24
        }
        Button {
            objectName: "returningGo"
            variant: "primary"
            size: "lg"
            text: qsTr("Open Portal")
            trailingIconName: "arrow-right"
            focus: true
            onClicked: step.host.leave(false)
        }
    }
}
