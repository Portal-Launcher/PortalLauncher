import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// For someone whose instances and accounts are already here: one screen that
// says what changed, offers the appearance choice, and gets out of the way.
SetupStep {
    id: step

    property bool changing: false
    // Whether the account has an answer is known once it is signed in; asked once, the question stays to be changed.
    property bool asks: false
    readonly property bool unanswered: Together.available && Together.enabled && Together.state !== "connecting" && Together.helpKnown && Together.helpAnswer.length === 0
    onUnansweredChanged: if (unanswered) asks = true
    onAsksChanged: if (asks) Together.helpTold()
    Component.onCompleted: asks = unanswered

    bare: true
    footer: false

    function primary() {
        host.leave(false)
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
                { icon: "layout-grid", text: qsTr("The library, instance pages and settings are rebuilt. The game starts the way it always did.") }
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
                text: qsTr("Your appearance came along: %1.").arg(Theme.dark ? qsTr("dark") : qsTr("light"))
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
                text: step.changing ? qsTr("Keep this") : qsTr("Change")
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

        // Somebody who came from before the question is asked it here, and may leave it: unanswered, nothing is sent.
        Panel {
            visible: step.asks
            width: parent.width
            height: askWords.height + 28

            Column {
                id: askWords
                x: 14
                y: 14
                width: parent.width - x - askButtons.width - 26
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("Help make Portal better?")
                    role: "strong"
                }
                Label {
                    width: parent.width
                    text: qsTr("Sends which features you use, what kind of PC you have with the names of its processor and graphics card, and how games start and crash. Change it any time in Settings.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
            }
            Row {
                id: askButtons
                anchors.right: parent.right
                anchors.rightMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Repeater {
                    model: [{ answer: "yes", text: qsTr("Yes") }, { answer: "no", text: qsTr("No") }]

                    Button {
                        required property var modelData
                        readonly property bool chosen: Together.helpAnswer === modelData.answer

                        objectName: "returningHelp-" + modelData.answer
                        size: "sm"
                        iconName: chosen ? "check" : ""
                        text: modelData.text
                        Accessible.name: chosen ? qsTr("%1, chosen").arg(modelData.text) : modelData.text
                        onClicked: Together.answerHelp(modelData.answer === "yes", true) // the words above name the hardware
                    }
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
