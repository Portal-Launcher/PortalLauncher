import QtQuick
import QtQuick.Templates as T
import Portal

// The section list beside the settings. It follows the page as it scrolls:
// the marker sits on the section at the top of the view. The section in view
// has a solid bar on the rail and a tinted fill; the one the keyboard is on has
// an outline instead, so the two read apart. A number says how many values in
// that section are not the default.
Item {
    id: rail

    property var sections: []
    property var panes: []
    property int current: 0
    // How many values differ from the default in a section that is not built yet.
    property var changedIn: i => 0
    // The section that holds the best answer to a search, marked so the eye goes there first.
    property string best: ""

    signal picked(int index)

    // Shorter in a short window, so every section and the switches under the list still fit.
    property int rowHeight: 34

    // Puts the keyboard on the section list, on the section in view.
    function focusCurrent() {
        const button = entries.itemAt(current)
        if (button && button.enabled)
            button.forceActiveFocus(Qt.TabFocusReason)
    }

    // The nearest section from `index` on, going `step`, that a filter has not emptied.
    // Which section's entry the item is, or -1.
    function entryIndex(item) {
        for (let i = 0; i < entries.count; i++) {
            if (entries.itemAt(i) === item)
                return i
        }
        return -1
    }

    function focusAt(index, step) {
        for (let i = index; i >= 0 && i < sections.length; i += step) {
            const button = entries.itemAt(i)
            if (button && button.enabled) {
                button.forceActiveFocus(Qt.TabFocusReason)
                return true
            }
        }
        return false
    }

    implicitHeight: sections.length * rowHeight

    // What the longest name needs beside its picture and the number that can follow it, measured at the weight
    // of the chosen one, so the list never changes its width as you walk it.
    readonly property int wanted: {
        let widest = 0
        for (const section of sections)
            widest = Math.max(widest, lengthOf(section.title))
        return Math.ceil(widest) + 8 + 35 + 34
    }
    function lengthOf(text) {
        return metrics.advanceWidth(text)
    }
    Label {
        id: sample
        visible: false
        role: "strong"
        font.weight: Font.DemiBold
    }
    FontMetrics {
        id: metrics
        font: sample.font
    }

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
                // Not "item": inside the Loader below that name is the Loader's own, still null
                // while the tip is being made, and the tip read its place from nothing.
                id: entry

                required property var modelData
                required property int index

                readonly property var pane: rail.panes[index] ? rail.panes[index].item : null
                readonly property bool selected: rail.current === index
                readonly property int shownCount: pane ? pane.shownCount : 0
                readonly property int changedCount: pane ? pane.changedCount : rail.changedIn(index)
                readonly property bool reachable: !SettingsUi.filtering || shownCount > 0
                readonly property bool isBest: SettingsUi.searching && rail.best === modelData.key && shownCount > 0
                // Hovered, or the controller is on it: there is no pointer then.
                readonly property bool pointedAt: hovered || (Pad.active && activeFocus)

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
                Accessible.description: isBest ? qsTr("Best match") : ""

                // Up and Down walk the list, Enter picks, like Space does.
                Keys.onReturnPressed: entry.click()
                Keys.onEnterPressed: entry.click()
                // Up and Down stay in the list. Up from the first section goes back to the search
                // field above it; Down from the last one stays put.
                Keys.onDownPressed: rail.focusAt(index + 1, 1)
                Keys.onUpPressed: {
                    if (!rail.focusAt(index - 1, -1))
                        entry.nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Home) {
                        rail.focusAt(0, 1)
                        event.accepted = true
                    } else if (event.key === Qt.Key_End) {
                        rail.focusAt(rail.sections.length - 1, -1)
                        event.accepted = true
                    }
                }

                background: Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radius
                    color: entry.selected ? Theme.alpha(Theme.accent, Theme.dark ? 0.2 : 0.18)
                         : entry.down ? Theme.hover : entry.hovered ? Theme.raised : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    FocusRing {
                        visible: entry.visualFocus
                    }
                }

                contentItem: Item {
                    opacity: entry.reachable ? 1 : 0.38

                    Icon {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: entry.modelData.icon
                        size: 15
                        color: entry.selected ? Theme.accentText : entry.hovered ? Theme.text : Theme.textDim

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    Label {
                        x: 35
                        width: parent.width - x - (SettingsUi.filtering ? (entry.shownCount > 0 ? 34 : 12) : (entry.changedCount > 0 ? 34 : 12))
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.title
                        role: "strong"
                        font.weight: entry.selected ? Font.DemiBold : Font.Medium
                        color: entry.selected || entry.hovered ? Theme.text : Theme.textMuted

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    // How many rows the search found here; the section with the best answer says so.
                    Label {
                        visible: SettingsUi.filtering && entry.shownCount > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.isBest ? qsTr("Best") : entry.shownCount
                        role: "small"
                        tabular: true
                        font.weight: entry.isBest ? Font.DemiBold : Font.Normal
                        color: entry.isBest ? Theme.accentText : Theme.textDim
                    }
                    Label {
                        visible: !SettingsUi.filtering && entry.changedCount > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.changedCount
                        role: "small"
                        tabular: true
                        color: Theme.textDim
                    }
                }

                // Only built for a row that has something to say, once it is hovered.
                Loader {
                    active: entry.changedCount > 0 && entry.pointedAt
                    sourceComponent: Tip {
                        text: entry.changedCount === 1 ? qsTr("1 setting changed from its default") : qsTr("%1 settings changed from their defaults").arg(entry.changedCount)
                        shown: entry.pointedAt && entry.changedCount > 0 && !SettingsUi.filtering
                        x: entry.width + 6
                        y: Math.round((entry.height - height) / 2)
                    }
                }
            }
        }
    }
}
