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
    // On where the bar has a width of its own that the tabs may be too long for: first the pictures go, then the counts,
    // then some of the room around the words. What is still too long moves along with the tab that is open.
    property bool fits: false
    readonly property int less: {
        if (!fits || width <= 0 || repeater.made < 0)
            return 0
        const all = []
        for (let i = 0; i < repeater.count; i++) {
            if (repeater.itemAt(i))
                all.push(repeater.itemAt(i))
        }
        const words = all.reduce((sum, tab) => sum + tab.wordWidth, 0) + Math.max(0, all.length - 1) * row.spacing
        const counts = all.reduce((sum, tab) => sum + tab.countWidth, 0)
        const icons = all.reduce((sum, tab) => sum + tab.iconWidth, 0)
        // The first and the last tab reach over the ends with the room around their words.
        const room = width + 24
        return words + counts + icons + all.length * 24 <= room ? 0 : words + counts + all.length * 24 <= room ? 1 : words + all.length * 24 <= room ? 2 : 3
    }
    readonly property int pad: less > 2 ? 6 : 12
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
        const key = bar.tabs[to].key
        tab.clicked()
        // The keyboard was on the tabs: it goes along to the new one, which may have been made anew by the press.
        if (held && heldTab)
            heldTab = { key: key, shown: true }
        else if (held)
            tab.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // A change of the list makes all of them anew. The keyboard was on one of them: it goes to the same one again, or
    // to the open one if that is gone, unless something else has taken it by then.
    property var heldTab: null
    function giveBack() {
        const was = heldTab
        heldTab = null
        if (!was)
            return
        const now = bar.Window.activeFocusItem
        let above = bar.parent
        while (above && above !== now)
            above = above.parent
        if (now && !above)
            return
        const at = bar.tabs.findIndex(t => t.key === was.key)
        const tab = repeater.itemAt(at >= 0 ? at : currentIndex)
        if (tab)
            tab.forceActiveFocus(was.shown ? Qt.TabFocusReason : Qt.OtherFocusReason)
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

    readonly property bool tooLong: fits && row.width - 2 * pad > width
    clip: tooLong
    implicitHeight: 40
    implicitWidth: row.implicitWidth - 2 * pad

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
        readonly property Item open: repeater.made >= 0 && repeater.count > 0 ? repeater.itemAt(bar.currentIndex) : null
        // The first word begins where the bar does, under the title and over what follows; the plate behind it reaches out.
        x: !bar.tooLong || !open ? -bar.pad : Math.max(bar.width - width + bar.pad, Math.min(-bar.pad, Math.round((bar.width - open.width) / 2 - open.x)))
        height: parent.height
        spacing: 4
        // Made one by one while the page loads, and not in order: they are shown once all of them are there.
        opacity: {
            for (let i = 0; repeater.made >= 0 && i < repeater.count; i++) {
                if (!repeater.itemAt(i))
                    return 0
            }
            return 1
        }

        Repeater {
            id: repeater
            // The tabs are made anew when the list changes, also when there are as many as before.
            property int made: 0
            model: bar.tabs
            onItemAdded: made++
            onItemRemoved: (index, item) => {
                made++
                if (item && item.activeFocus) {
                    bar.heldTab = { key: item.modelData.key, shown: item.visualFocus }
                    Qt.callLater(bar.giveBack)
                }
            }

            T.AbstractButton {
                id: tab

                required property var modelData
                required property int index
                readonly property bool selected: bar.currentIndex === index
                objectName: bar.objectName.length > 0 ? bar.objectName + "-" + modelData.key : ""

                height: row.height
                implicitWidth: content.implicitWidth + 2 * bar.pad
                // What each part of it takes, also while it is left out.
                readonly property real wordWidth: word.implicitWidth
                readonly property real countWidth: modelData.count !== undefined && modelData.count !== null ? number.implicitWidth + content.spacing : 0
                readonly property real iconWidth: bar.pictures && !!modelData.icon ? 15 + content.spacing : 0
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
                            visible: bar.pictures && bar.less < 1 && !!tab.modelData.icon
                            name: tab.modelData.icon || ""
                            size: 15
                            color: tab.selected ? Theme.text : Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            id: word
                            text: tab.modelData.label
                            role: "strong"
                            font.weight: tab.selected ? Font.DemiBold : Font.Medium
                            color: tab.selected || tab.hovered ? Theme.text : Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            id: number
                            visible: bar.less < 2 && tab.modelData.count !== undefined && tab.modelData.count !== null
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
        x: target ? row.x + target.x + bar.pad : 0
        width: target ? target.width - 2 * bar.pad : 0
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
