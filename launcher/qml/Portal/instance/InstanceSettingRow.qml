import QtQuick
import Portal

// One setting: what it is on the left, its control on the right. With
// `stacked` the control gets the full width underneath instead.
Item {
    id: row

    property string title
    property string detail
    property bool divider: true
    property bool stacked: false
    property bool dimmed: false
    property bool overridden: false      // differs from the launcher default
    default property alias control: slot.data
    readonly property real slotWidth: width - 32

    signal resetRequested()

    width: parent ? parent.width : 0
    implicitHeight: stacked ? words.height + slot.height + 38 : Math.max(58, words.height + 26, slot.height + 24)
    opacity: dimmed ? 0.45 : 1
    enabled: !dimmed

    Behavior on opacity {
        NumberAnimation { duration: Theme.fast }
    }

    Rectangle {
        visible: row.divider
        x: 16
        width: parent.width - 32
        height: 1
        color: Theme.line
    }

    Column {
        id: words
        x: 16
        y: row.stacked ? 14 : Math.round((row.height - height) / 2)
        width: row.stacked ? row.width - 32 : row.width - 32 - slot.width - 24
        spacing: 3

        Row {
            spacing: 6

            Label {
                text: row.title
                role: "strong"
            }
            Loader {
                active: row.overridden
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: IconButton {
                    extent: 20
                    iconSize: 12
                    iconName: "rotate-ccw"
                    tip: qsTr("Back to the launcher default")
                    onClicked: row.resetRequested()
                }
            }
        }
        Label {
            visible: row.detail.length > 0
            width: parent.width
            text: row.detail
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    Row {
        id: slot
        x: row.stacked ? 16 : row.width - 16 - width
        y: row.stacked ? words.y + words.height + 12 : Math.round((row.height - height) / 2)
        spacing: 8
    }
}
