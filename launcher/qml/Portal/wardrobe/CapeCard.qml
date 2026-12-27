import QtQuick
import QtQuick.Templates as T
import Portal

// One cape the account has, on the back of the skin from the stage: what it is called, and what it was given for.
// Without a cape it is the card that takes the cape off.
T.AbstractButton {
    id: card

    property url skinFile
    property bool slim: false
    property url file                // the cape, or nothing for "No cape"
    property string name
    property string about
    property bool selected: false
    property bool worn: false        // the cape on the account right now
    property bool current: false     // where the keyboard is; the shelf moves it

    readonly property bool none: file.toString().length === 0

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    scale: down ? 0.985 : 1

    Accessible.role: Accessible.RadioButton
    Accessible.name: worn ? qsTr("%1, on your account").arg(name) : name
    Accessible.description: about
    Accessible.checked: selected
    Accessible.onPressAction: card.click()

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: card.hovered || card.down ? Theme.raised : Theme.surface
        border.width: card.selected ? 2 : 1
        border.color: card.selected ? Theme.accent : card.hovered ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
        FocusRing {
            visible: card.current
            ringRadius: Theme.radiusLg
        }
    }

    contentItem: Item {
        Rectangle {
            id: well
            x: 8
            y: 8
            width: 88
            height: parent.height - 16
            radius: Theme.radius
            color: Theme.sunken
            // From the head to the knees: the cape is what is looked at, so it is drawn large.
            clip: true

            StillFigure {
                anchors.horizontalCenter: parent.horizontalCenter
                y: -5
                width: 112
                height: 152
                file: card.skinFile
                cape: card.file
                slim: card.slim
                shadow: false
                yaw: 204
                pitch: 6
            }
        }
        Column {
            anchors.left: well.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Label {
                id: title
                width: parent.width
                text: card.name
                role: "strong"
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
            Label {
                width: parent.width
                visible: text.length > 0
                text: card.about
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                // What the name and the last line leave of it.
                maximumLineCount: 6 - title.lineCount - (card.worn ? 1 : 0)
                lineHeight: 1.2
            }
            Row {
                visible: card.worn
                width: parent.width
                spacing: 6

                Icon {
                    id: tick
                    name: "check"
                    size: 13
                    color: Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width - tick.width - parent.spacing
                    text: qsTr("On your account")
                    role: "meta"
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 10
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }
}
