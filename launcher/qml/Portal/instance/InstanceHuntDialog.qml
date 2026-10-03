import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// Finds the one mod that breaks the game by elimination: half the suspects
// are switched off, the player tests, and the answer halves the list again.
Dialog {
    id: dialog

    property var health: null
    property var instance: null
    readonly property var hunt: health ? health.hunt : null
    readonly property bool found: hunt !== null && hunt.culprit.length > 0
    readonly property bool testing: instance !== null && (instance.launching || instance.running)

    objectName: "huntDialog"
    width: Math.min(540, parent.width - 48)
    title: found ? qsTr("Found it") : qsTr("Find the mod that breaks the game")
    subtitle: found ? "" : qsTr("Portal switches half of the suspects off, you launch and say whether it still crashes. Each answer halves the list. Your own setup is put back when this ends.")
    onClosed: if (health) health.stopHunt()

    Column {
        visible: dialog.hunt !== null && !dialog.found
        width: parent.width
        spacing: 12

        Row {
            spacing: 10

            Label {
                text: dialog.hunt ? qsTr("Round %1 of about %2").arg(dialog.hunt.round).arg(dialog.hunt.rounds) : ""
                role: "meta"
                color: Theme.textMuted
            }
        }
        ProgressBar {
            width: parent.width
            value: dialog.hunt ? (dialog.hunt.round - 1) / dialog.hunt.rounds : 0
        }
        Label {
            width: parent.width
            text: dialog.hunt ? qsTr("%1 mods still under suspicion").arg(InstanceWords.count(dialog.hunt.suspects)) : ""
            role: "heading"
            tabular: true
        }
        Label {
            width: parent.width
            text: dialog.testing ? qsTr("The game is starting with half of them off. Play to the point where it used to crash, close it, then answer below.")
                                 : qsTr("Half of them are off for this round. Launch, play to the point where it used to crash, then answer.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
        Row {
            topPadding: 4
            spacing: 8

            Button {
                objectName: "huntLaunch"
                iconName: dialog.testing ? "square" : "play"
                text: dialog.testing ? qsTr("Stop the game") : qsTr("Launch test")
                onClicked: dialog.testing ? Library.stop(dialog.instance) : Library.launch(dialog.instance)
            }
            Button {
                objectName: "huntCrashes"
                iconName: "circle-alert"
                text: qsTr("It still crashes")
                onClicked: dialog.health.answerHunt(true)
            }
            Button {
                objectName: "huntWorks"
                iconName: "circle-check"
                text: qsTr("It works now")
                onClicked: dialog.health.answerHunt(false)
            }
        }
    }

    Column {
        visible: dialog.found
        width: parent.width
        spacing: 10

        Row {
            spacing: 12

            Rectangle {
                width: 40
                height: 40
                radius: 10
                color: Theme.alpha(Theme.danger, 0.14)

                Icon {
                    anchors.centerIn: parent
                    name: "bug"
                    size: 18
                    color: Theme.danger
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Label {
                    text: dialog.hunt ? dialog.hunt.culprit : ""
                    role: "title"
                }
                Label {
                    text: dialog.hunt ? qsTr("Version %1").arg(dialog.hunt.culpritVersion) : ""
                    role: "small"
                    color: Theme.textMuted
                }
            }
        }
        Label {
            width: parent.width
            text: qsTr("With this one mod off, the game runs. Everything else is back the way you had it.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    actions: [
        Button {
            visible: !dialog.found
            variant: "ghost"
            text: qsTr("Stop and put everything back")
            onClicked: dialog.close()
        },
        Button {
            visible: dialog.found
            variant: "ghost"
            text: qsTr("Look for an update")
            onClicked: {
                App.openLegacy("projectPage", dialog.hunt.culprit)
                dialog.close()
            }
        },
        Button {
            objectName: "huntDisable"
            visible: dialog.found
            variant: "primary"
            text: qsTr("Keep it off")
            onClicked: {
                dialog.health.finishHunt(true)
                dialog.close()
            }
        }
    ]
}
