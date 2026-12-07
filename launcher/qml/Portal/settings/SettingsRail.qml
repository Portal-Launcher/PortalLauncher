import QtQuick
import QtQuick.Templates as T
import Portal

// The section list beside the settings. It follows the page as it scrolls:
// the marker sits on the section at the top of the view. The section in view
// has a solid bar on the rail and a tinted fill; the one the keyboard is on has
// an outline instead, so the two read apart. A dot means that section has a
// value that is not the default.
Item {
    id: rail

    property var sections: []
    property var panes: []
    property int current: 0
    // How many values differ from the default in a section that is not built yet.
    property var changedIn: i => 0

    signal picked(int index)

    readonly property int rowHeight: 34

    // Puts the keyboard on the section list, on the section in view.
    function focusCurrent() {
        const button = entries.itemAt(current)
        if (button && button.enabled)
            button.forceActiveFocus(Qt.TabFocusReason)
    }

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
        y: rail.current * rail.rowHeight + 6
        width: 3
        height: rail.rowHeight - 12
        radius: 1.5
        color: Theme.accent

        // Not while the page is out of sight: built ahead, the rail finds its section after
        // the panes are laid out, and the slide kept the window drawing for nobody.
        Behavior on y {
            enabled: rail.visible
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    Column {
        x: 8
        width: parent.width - 8

        Repeater {
            id: entries
            model: rail.sections

            T.AbstractButton {
                id: item

                required property var modelData
                required property int index

                readonly property var pane: rail.panes[index] ? rail.panes[index].item : null
                readonly property bool selected: rail.current === index
                readonly property int shownCount: pane ? pane.shownCount : 0
                readonly property int changedCount: pane ? pane.changedCount : rail.changedIn(index)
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

                // Up and Down walk the list, Enter picks, like Space does.
                Keys.onReturnPressed: item.click()
                Keys.onEnterPressed: item.click()
                Keys.onDownPressed: item.nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onUpPressed: item.nextItemInFocusChain(false).forceActiveFocus(Qt.TabFocusReason)

                background: Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radius
                    color: item.selected ? Theme.alpha(Theme.accent, Theme.dark ? 0.2 : 0.18)
                         : item.down ? Theme.hover : item.hovered ? Theme.raised : "transparent"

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
                        color: item.selected ? Theme.accentText : item.hovered ? Theme.text : Theme.textDim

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
