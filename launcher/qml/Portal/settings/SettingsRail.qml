import QtQuick
import QtQuick.Templates as T
import Portal

// The section list beside the settings. It follows the page as it scrolls:
// the marker sits on the section at the top of the view. A dot means that
// section has a value that is not the default.
Item {
    id: rail

    property var sections: []
    property var panes: []
    property int current: 0

    signal picked(int index)

    readonly property int rowHeight: 34

    implicitHeight: sections.length * rowHeight

    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Settings sections")

    Rectangle {
        x: 0
        width: 1
        height: parent.height
        color: Theme.line
    }
    Rectangle {
        x: 0
        y: rail.current * rail.rowHeight + 8
        width: 2
        height: rail.rowHeight - 16
        radius: 1
        color: Theme.accent

        Behavior on y {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    Column {
        x: 8
        width: parent.width - 8

        Repeater {
            model: rail.sections

            T.AbstractButton {
                id: item

                required property var modelData
                required property int index

                readonly property var pane: rail.panes[index] ? rail.panes[index].item : null
                readonly property bool selected: rail.current === index
                readonly property int shownCount: pane ? pane.shownCount : 0
                readonly property int changedCount: pane ? pane.changedCount : 0
                readonly property bool reachable: !SettingsUi.filtering || shownCount > 0

                objectName: "settingsNav-" + modelData.key
                width: parent.width
                height: rail.rowHeight
                enabled: reachable
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                onClicked: rail.picked(index)

                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.title
                Accessible.selected: selected

                background: Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radius
                    color: item.down ? Theme.hover : item.hovered ? Theme.raised : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    FocusRing {
                        visible: item.visualFocus
                    }
                }

                contentItem: Item {
                    opacity: item.reachable ? 1 : 0.38

                    Icon {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: item.modelData.icon
                        size: 15
                        color: item.selected || item.hovered ? Theme.text : Theme.textDim

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    Label {
                        x: 35
                        width: parent.width - x - (SettingsUi.filtering ? (item.shownCount > 0 ? 34 : 12) : (item.changedCount > 0 ? 34 : 12))
                        anchors.verticalCenter: parent.verticalCenter
                        text: item.modelData.title
                        role: "strong"
                        font.weight: item.selected ? Font.DemiBold : Font.Medium
                        color: item.selected || item.hovered ? Theme.text : Theme.textMuted

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    Label {
                        visible: SettingsUi.filtering && item.shownCount > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: item.shownCount
                        role: "small"
                        tabular: true
                        color: Theme.textDim
                    }
                    Rectangle {
                        visible: !SettingsUi.filtering && item.changedCount > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 6
                        height: 6
                        radius: 3
                        color: Theme.accent
                    }
                }

                // Only built for a row that has something to say, once it is hovered.
                Loader {
                    active: item.changedCount > 0 && item.hovered
                    sourceComponent: Tip {
                        text: item.changedCount === 1 ? qsTr("1 setting changed from its default") : qsTr("%1 settings changed from their defaults").arg(item.changedCount)
                        shown: item.hovered && item.changedCount > 0 && !SettingsUi.filtering
                        x: item.width + 6
                        y: Math.round((item.height - height) / 2)
                    }
                }
            }
        }
    }
}
