import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// Every newer version for one instance in one place, before any is taken: the
// list on the left with what is chosen, the one in hand on the right with what it
// changes and what it would bring along, and the run at the foot. Held, skipped
// and pack-set ones are listed below the rest, each saying why it is there.
// Keyboard: arrows move, Space chooses, Ctrl+A chooses all, Enter starts. A controller's A
// chooses, and Update below starts.
Dialog {
    id: review

    property var content: null
    property var instance: null
    // Set by whoever opens it: the pack an instance was made from, when one is newer.
    property string packVersion: ""
    property string packName: ""

    signal packRequested()
    signal runStarted()

    readonly property string instanceId: instance ? instance.instanceId : ""
    readonly property var state: {
        const r = Updates.revision
        return instanceId.length > 0 ? Updates.stateFor(instanceId) : ({})
    }
    // Counted ones first, then the ones a choice set aside.
    readonly property var rows: {
        const r = Updates.revision
        if (!visible || instanceId.length === 0)
            return []
        const all = Updates.offers(instanceId)
        const rank = o => o.counted ? 0 : o.packSet ? 1 : o.skipped ? 2 : 3
        return all.slice().sort((a, b) => rank(a) - rank(b) || a.title.localeCompare(b.title))
    }
    property var chosen: ({})
    readonly property var chosenKeys: rows.filter(o => chosen[o.key] === true && !o.held).map(o => o.key)
    readonly property var plan: {
        const r = Updates.revision
        return visible && chosenKeys.length > 0 ? Updates.plan(instanceId, chosenKeys) : ({ count: 0, size: 0, risky: 0, adds: [], drops: [], rows: [] })
    }
    property int cursor: 0
    // The rows are put in order again whenever a check or an update moves on: the cursor stays on its mod.
    property string cursorKey: ""
    onCursorChanged: cursorKey = cursor >= 0 && cursor < rows.length ? rows[cursor].key : ""
    onRowsChanged: {
        if (rows.length === 0)
            return
        const was = cursor
        const at = rows.findIndex(o => o.key === cursorKey)
        cursor = at >= 0 ? at : Math.max(0, Math.min(cursor, rows.length - 1))
        cursorKey = rows[cursor].key
        if (cursor !== was)
            Qt.callLater(() => list.positionViewAtIndex(review.cursor, ListView.Contain))
    }
    readonly property var current: cursor >= 0 && cursor < rows.length ? rows[cursor] : null
    readonly property bool running: instance !== null && (instance.running || instance.launching)

    function openFor(key) {
        const next = {}
        for (const o of Updates.offers(instanceId))
            next[o.key] = o.counted
        chosen = next
        open()
        Qt.callLater(() => {
            const at = key ? rows.findIndex(o => o.key === key) : 0
            cursor = Math.max(0, at)
            list.positionViewAtIndex(cursor, ListView.Contain)
            list.forceActiveFocus()
        })
    }

    function toggle(key) {
        const row = rows.find(o => o.key === key)
        if (!row || row.held)
            return
        const next = Object.assign({}, chosen)
        next[key] = next[key] !== true
        chosen = next
    }

    function chooseAll(on) {
        const next = {}
        for (const o of rows)
            next[o.key] = on && o.counted
        chosen = next
    }

    function start() {
        if (chosenKeys.length === 0)
            return
        Updates.start(instanceId, chosenKeys)
        runStarted()
        close()
    }

    function groupOf(o) {
        return !o ? "" : o.counted ? "counted" : o.packSet ? "packSet" : o.skipped ? "skipped" : "held"
    }

    function sizeText(bytes) {
        if (!bytes || bytes <= 0)
            return ""
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
        return qsTr("%1 MB").arg((bytes / 1024 / 1024).toFixed(bytes < 10 * 1024 * 1024 ? 1 : 0))
    }

    objectName: "updatesReview"
    width: Math.min(940, parent ? parent.width - 48 : 940)
    title: {
        const n = rows.filter(o => o.counted).length
        return n === 0 ? qsTr("Nothing waiting for %1").arg(instance ? instance.name : "") : qsTr("%Ln updates for %2", "", n).arg(instance ? instance.name : "")
    }
    subtitle: {
        const s = review.state
        const looked = s.checkedAt > 0 ? qsTr("Looked %1.").arg(Format.agoInside(s.checkedAt)) : ""
        return looked + " " + qsTr("Each file is fetched and checked before the one it replaces is touched, and the whole run can be undone from History.")
    }

    // The pack's own update, when there is one: it decides most of these versions.
    Rectangle {
        visible: review.packVersion.length > 0
        width: parent.width
        height: visible ? packRow.height + 20 : 0
        radius: Theme.radius
        color: Theme.alpha(Theme.accent, Theme.dark ? 0.12 : 0.1)

        Row {
            id: packRow
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 24
            spacing: 10

            Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: "package"
                size: 16
                color: Theme.accentText
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 26 - packButton.width - 10
                wrapMode: Text.WordWrap
                text: qsTr("%1 %2 is out. The pack sets the versions of its own mods, so its update comes first; these are what is left after it.").arg(review.packName).arg(review.packVersion)
            }
            Button {
                id: packButton
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                variant: "primary"
                iconName: "arrow-up"
                text: qsTr("Update the pack")
                onClicked: {
                    review.close()
                    review.packRequested()
                }
            }
        }
    }

    // The game holds its files open: they are fetched now and swapped when it closes.
    Row {
        visible: review.running
        width: parent.width
        spacing: 8

        Icon {
            name: "clock"
            size: 14
            color: Theme.warning
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 22
            wrapMode: Text.WordWrap
            role: "small"
            text: qsTr("%1 is running. The new files are fetched now and put in place when it closes.").arg(review.instance ? review.instance.name : "")
        }
    }

    Item {
        width: parent.width
        height: Math.max(260, Math.min(470, (review.parent ? review.parent.height : 700) - 300))

        ListView {
            id: list
            objectName: "updatesList"
            width: Math.min(400, parent.width * 0.45)
            // Ends on the last whole row that fits, so nothing is cut through the middle at rest.
            height: {
                let end = 0
                for (let i = 0; i < review.rows.length; i++) {
                    const heads = review.groupOf(review.rows[i]) !== "counted" && (i === 0 || review.groupOf(review.rows[i - 1]) !== review.groupOf(review.rows[i]))
                    const next = end + 50 + (heads ? 30 : 0)
                    if (next > parent.height)
                        return Math.max(end, Math.min(parent.height, 50))
                    end = next
                }
                return parent.height
            }
            clip: true
            model: review.rows
            currentIndex: review.cursor
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Updates")

            ScrollBar.vertical: ScrollBar {}

            // The right stick reads the details beside the list: the list keeps its row, and the
            // changes of a long update can be read without a control in there to land on.
            function padScroll(x, y) {
                if (side.contentHeight <= side.height || Math.abs(y) < 0.01)
                    return false
                side.contentY = Math.max(0, Math.min(side.contentHeight - side.height, side.contentY + y * 14))
                return true
            }

            Keys.onPressed: event => {
                switch (event.key) {
                // Past the first or last row the keyboard moves on, out of the list.
                case Qt.Key_Down:
                    if (review.cursor >= review.rows.length - 1)
                        return
                    review.cursor = review.cursor + 1
                    break
                case Qt.Key_Up:
                    if (review.cursor <= 0)
                        return
                    review.cursor = review.cursor - 1
                    break
                case Qt.Key_Home: review.cursor = 0; break
                case Qt.Key_End: review.cursor = review.rows.length - 1; break
                case Qt.Key_Space: if (review.current) review.toggle(review.current.key); break
                case Qt.Key_A:
                    if (!(event.modifiers & Qt.ControlModifier))
                        return
                    review.chooseAll(review.chosenKeys.length < review.rows.filter(o => o.counted).length)
                    break
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    if (event.isAutoRepeat)
                        break
                    // A controller's A ticks the row, as a click on its box does; Update is the
                    // button below. Return on a keyboard starts, with Space to tick.
                    if (Pad.active) {
                        if (review.current && !review.current.held)
                            review.toggle(review.current.key)
                    } else {
                        review.start()
                    }
                    break
                default: return
                }
                list.positionViewAtIndex(review.cursor, ListView.Contain)
                event.accepted = true
            }


            delegate: Item {
                id: entry

                required property var modelData
                required property int index
                readonly property string group: review.groupOf(modelData)
                // The first of the held, skipped or pack-set ones says what follows.
                readonly property bool heads: group !== "counted" && (index === 0 || review.groupOf(review.rows[index - 1]) !== group)
                readonly property bool here: review.cursor === index
                readonly property bool on: review.chosen[modelData.key] === true && !modelData.held

                width: list.width - 10
                height: 50 + (heads ? 30 : 0)

                Label {
                    visible: entry.heads
                    x: 10
                    y: 10
                    text: entry.group === "packSet" ? qsTr("Set by the pack") : entry.group === "skipped" ? qsTr("Skipped versions") : qsTr("Held")
                    role: "caption"
                    color: Theme.textDim
                }
                Item {
                    id: line
                    y: entry.heads ? 30 : 0
                    width: parent.width
                    height: 50
                }

                Rectangle {
                    x: 0
                    y: line.y + 1
                    width: parent.width
                    height: 48
                    radius: Theme.radius
                    color: entry.here ? Theme.accentWash : entryHover.hovered ? Theme.hover : "transparent"

                    // Keys mark the row they are on, not the whole list.
                    FocusRing {
                        anchors.margins: 1
                        radius: Theme.radius - 1
                        border.width: 1.5
                        visible: list.activeFocus && entry.here
                    }
                }
                HoverHandler {
                    id: entryHover
                }
                Tip {
                    text: rowTitle.truncated ? entry.modelData.title : ""
                    shown: entryHover.hovered || (list.activeFocus && entry.here)
                }
                TapHandler {
                    onTapped: {
                        review.cursor = entry.index
                        list.forceActiveFocus()
                    }
                }

                CheckBox {
                    x: 10
                    anchors.verticalCenter: line.verticalCenter
                    visible: !entry.modelData.held
                    checked: entry.on
                    focusPolicy: Qt.NoFocus
                    onToggled: {
                        review.toggle(entry.modelData.key)
                        checked = Qt.binding(() => entry.on)
                    }
                    Accessible.name: qsTr("Update %1").arg(entry.modelData.title)
                }
                Icon {
                    x: 14
                    anchors.verticalCenter: line.verticalCenter
                    visible: entry.modelData.held
                    name: "pin"
                    size: 14
                    color: Theme.textMuted
                }
                Label {
                    x: 40
                    y: line.y + 8
                    width: parent.width - x - sizeLabel.width - 18
                    id: rowTitle
                    elide: Text.ElideRight
                    text: entry.modelData.title
                    role: "strong"
                    color: entry.modelData.counted || entry.on ? Theme.text : Theme.textMuted
                }
                Row {
                    id: change
                    x: 40
                    y: line.y + 28
                    width: parent.width - x - 10
                    spacing: 6

                    // Old to new, boiled down to what differs; the beta mark and the warning keep their room.
                    VersionPair {
                        objectName: "reviewVersions"
                        anchors.verticalCenter: parent.verticalCenter
                        room: change.width - (channelMark.visible ? channelMark.implicitWidth + 6 : 0) - (riskMark.visible ? 18 : 0) - (crashMark.visible ? crashMark.implicitWidth + 6 : 0)
                        from: entry.modelData.from
                        to: entry.modelData.to
                        fromFull: entry.modelData.fromFull || ""
                        toFull: entry.modelData.toFull || ""
                        fromColor: Theme.textDim
                        toColor: Theme.textMuted
                    }
                    Label {
                        id: channelMark
                        visible: entry.modelData.channel === "beta" || entry.modelData.channel === "alpha"
                        anchors.verticalCenter: parent.verticalCenter
                        text: InstanceWords.channel(entry.modelData.channel)
                        role: "caption"
                        color: Theme.warning
                    }
                    Label {
                        id: crashMark
                        objectName: "reviewCrashed"
                        visible: entry.modelData.crashSkipped === true
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Left out after a crash")
                        role: "caption"
                        color: Theme.warning
                    }
                    Icon {
                        id: riskMark
                        visible: entry.modelData.risky === true
                        anchors.verticalCenter: parent.verticalCenter
                        name: entry.modelData.browserOnly ? "globe" : "triangle-alert"
                        size: 12
                        color: Theme.warning
                    }
                }
                Label {
                    id: sizeLabel
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: line.verticalCenter
                    text: review.sizeText(entry.modelData.size)
                    role: "small"
                    tabular: true
                    color: Theme.textDim
                }
            }
        }

        Rectangle {
            x: list.width + 12
            width: 1
            height: parent.height
            color: Theme.line
        }

        Flickable {
            id: side
            x: list.width + 26
            width: parent.width - x
            height: parent.height
            clip: true
            contentHeight: sideColumn.height
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {}

            Column {
                id: sideColumn
                width: side.width - 14
                spacing: 10

                Label {
                    width: parent.width
                    text: review.current ? review.current.title : ""
                    role: "title"
                }
                InstanceContentOffer {
                    width: parent.width
                    roomy: true
                    content: review.content
                    item: review.current && review.content ? review.content.byUpdateKey(review.current.key) : null
                    tint: Theme.accentText
                    onUpdateRequested: {
                        Updates.start(review.instanceId, [review.current.key])
                        review.runStarted()
                        review.close()
                    }
                }
            }
        }
    }

    // What the chosen ones come to. A long list of what comes along is named in part on the line
    // and in full on hover.
    Item {
        width: parent.width
        height: 22

        HoverHandler {
            id: footHover
        }
        Tip {
            text: review.plan && review.plan.adds && review.plan.adds.length > 2 ? qsTr("Brings in %1").arg(review.plan.adds.map(a => a.title).join(", ")) : footLine.truncated ? footLine.text : ""
            // Also while the keyboard is on Update, where the whole of it is what is being agreed to.
            shown: footHover.hovered || startButton.visualFocus
        }
        Label {
            id: footLine
            objectName: "reviewFoot"
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            role: "small"
            color: Theme.textMuted
            text: {
                const p = review.plan
                if (review.chosenKeys.length === 0)
                    return qsTr("Nothing chosen yet. Pick the ones to update.")
                const bits = [qsTr("%Ln chosen", "", review.chosenKeys.length), review.sizeText(p.size)]
                if (p.adds.length > 2)
                    bits.push(qsTr("brings in %1, %2 and %3 more").arg(p.adds[0].title).arg(p.adds[1].title).arg(p.adds.length - 2))
                else if (p.adds.length > 0)
                    bits.push(qsTr("brings in %1").arg(p.adds.map(a => a.title).join(qsTr(" and "))))
                if (p.drops.length > 0)
                    bits.push(qsTr("%Ln no longer needed", "", p.drops.length))
                if (p.risky > 0)
                    bits.push(qsTr("%Ln worth a look first", "", p.risky))
                return bits.filter(b => b.length > 0).join(", ")
            }
        }
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Look again")
            iconName: "refresh-cw"
            enabled: review.state.state !== "checking"
            onClicked: Updates.check(review.instanceId)
        },
        Button {
            text: qsTr("Cancel")
            onClicked: review.close()
        },
        Button {
            id: startButton
            objectName: "updatesStart"
            variant: "primary"
            iconName: "arrow-up"
            enabled: review.chosenKeys.length > 0
            text: review.chosenKeys.length === 0 ? qsTr("Update") : qsTr("Update %Ln", "", review.chosenKeys.length)
            onClicked: review.start()
        }
    ]
}
