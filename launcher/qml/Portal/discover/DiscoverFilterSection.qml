import QtQuick
import QtQuick.Templates as T
import Portal

// One folding group of the filter list. The page remembers which groups are
// open, so a group stays the way it was left.
Item {
    id: section

    required property Item host
    property string key
    property string title
    // Ticked options inside, shown on the header while the group is folded.
    property int active: 0
    // A short word for the header while folded, for a group that has no ticks.
    property string summary: ""
    default property alias content: body.data

    readonly property bool open: host.sectionOpen(key)

    width: parent ? parent.width : 0
    height: head.height + fold.height

    T.AbstractButton {
        id: head
        objectName: "discoverSection-" + section.key
        width: parent.width
        height: 30
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus

        Accessible.role: Accessible.Button
        Accessible.name: section.open ? qsTr("%1, open").arg(section.title) : qsTr("%1, collapsed").arg(section.title)
        Accessible.onPressAction: head.clicked()

        onClicked: section.host.setSection(section.key, !section.open)
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()

        contentItem: Item {
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28 - (pill.visible ? pill.width + 8 : 0)
                text: section.title
                role: "group"
                color: head.hovered || head.visualFocus ? Theme.text : Theme.textMuted
            }
            Rectangle {
                id: pill
                visible: !section.open && (section.active > 0 || section.summary.length > 0)
                anchors.right: chevron.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: tally.implicitWidth + 14
                height: 18
                radius: 9
                color: Theme.accentWash

                Label {
                    id: tally
                    anchors.centerIn: parent
                    text: section.active > 0 ? section.active : section.summary
                    role: "caption"
                    tabular: true
                    color: Theme.accentText
                }
            }
            Icon {
                id: chevron
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                name: "chevron-down"
                size: 14
                color: head.hovered ? Theme.text : Theme.textDim
                rotation: section.open ? 0 : -90

                Behavior on rotation {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
        }

        background: Rectangle {
            x: -6
            width: parent.width + 12
            radius: Theme.radiusSm
            color: head.down ? Theme.pressed : head.hovered ? Theme.hover : "transparent"

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }

            FocusRing {
                visible: head.visualFocus
                ringRadius: Theme.radiusSm
            }
        }
    }

    Item {
        id: fold
        y: head.height
        width: parent.width
        height: section.open ? body.height : 0
        clip: true
        visible: height > 0.5

        Behavior on height {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        Column {
            id: body
            width: parent.width
        }
    }
}
