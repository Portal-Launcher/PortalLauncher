import QtQuick
import QtQuick.Templates as T
import Portal

// Underlined tabs for switching sections inside a page.
// tabs: [{ key, label, icon, count }]
Item {
    id: bar
    property var tabs: []
    // The underline; a page can tint it (the instance page takes it from the cover).
    property color accent: Theme.accent
    // The line under all of them; off for tabs that stand under other tabs.
    property bool ruled: true
    // Off where the words alone have to do: a small window, or a language with long ones.
    property bool pictures: true
    property string current: tabs.length > 0 ? tabs[0].key : ""
    signal picked(string key)

    function currentTab() {
        return repeater.count > 0 ? repeater.itemAt(currentIndex) : null
    }

    // The tab before (-1) or after (1) the current one, the way a click picks it: LB and RB.
    function step(by) {
        const to = Math.max(0, Math.min(bar.tabs.length - 1, currentIndex + by))
        const tab = to !== currentIndex ? repeater.itemAt(to) : null
        if (!tab)
            return false
        const was = repeater.itemAt(currentIndex)
        const held = was !== null && was.activeFocus
        tab.clicked()
        // The keyboard was on the tabs: it goes along to the new one.
        if (held)
            tab.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // The id of this item is also `tabs`, and an id wins over the property of the
    // same name, so the list has to be reached as bar.tabs.
    readonly property int currentIndex: {
        const list = bar.tabs
        for (let i = 0; i < list.length; i++) {
            if (list[i].key === current)
                return i
        }
        return 0
    }

    implicitHeight: 40
    implicitWidth: row.implicitWidth

    Accessible.role: Accessible.PageTabList

    Rectangle {
        visible: bar.ruled
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
    }

    Row {
        id: row
        height: parent.height
        spacing: 4

        Repeater {
            id: repeater
            // The tabs are made anew when the list changes, also when there are as many as before.
            property int made: 0
            model: bar.tabs
            onItemAdded: made++
            onItemRemoved: made++

            T.AbstractButton {
                id: tab

                required property var modelData
                required property int index
                readonly property bool selected: bar.currentIndex === index
                objectName: bar.objectName.length > 0 ? bar.objectName + "-" + modelData.key : ""

                height: row.height
                implicitWidth: content.implicitWidth + 24
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                // Qt presses a button on Space alone.
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
                // The owner usually binds `current` to its own state and changes that
                // state in onPicked. Assigning here first would break that binding, so
                // only do it when nobody reacted.
                onClicked: {
                    const before = bar.current
                    bar.picked(modelData.key)
                    if (bar.current === before && before !== modelData.key)
                        bar.current = modelData.key
                }

                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.label
                Accessible.selected: selected

                background: Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 6
                    radius: Theme.radiusSm
                    color: tab.selected ? "transparent" : tab.down ? Theme.hover : tab.hovered ? Theme.raised : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    FocusRing {
                        visible: tab.visualFocus
                        ringRadius: Theme.radiusSm
                    }
                }
                contentItem: Item {
                    Row {
                        id: content
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -1
                        spacing: 7

                        Icon {
                            visible: bar.pictures && !!tab.modelData.icon
                            name: tab.modelData.icon || ""
                            size: 15
                            color: tab.selected ? Theme.text : Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: tab.modelData.label
                            role: "strong"
                            font.weight: tab.selected ? Font.DemiBold : Font.Medium
                            color: tab.selected || tab.hovered ? Theme.text : Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            visible: tab.modelData.count !== undefined && tab.modelData.count !== null
                            text: tab.modelData.count !== undefined ? String(tab.modelData.count) : ""
                            role: "small"
                            tabular: true
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        readonly property Item target: repeater.made >= 0 && repeater.count > 0 ? repeater.itemAt(bar.currentIndex) : null
        anchors.bottom: parent.bottom
        x: target ? target.x + 12 : 0
        width: target ? target.width - 24 : 0
        height: 2
        radius: 1
        color: bar.accent

        Behavior on x {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on width {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
}
