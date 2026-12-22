import QtQuick
import Portal

// One section of the settings page. Its head is the name set large, a small
// count of what is in it, a sentence on what lives here, and then the
// facts of this PC the rows below act on (`facts`, a SettingsFacts). Then the
// groups of rows.
Column {
    id: section

    property string title
    property string intro
    default property alias content: body.data
    property alias facts: factSlot.data

    readonly property int shownCount: {
        let n = 0
        for (const child of body.children) {
            if (child.isSettingsGroup)
                n += child.shownCount
        }
        return n
    }
    readonly property int changedCount: {
        let n = 0
        for (const child of body.children) {
            if (child.isSettingsGroup)
                n += child.changedCount
        }
        return n
    }
    readonly property bool wanted: !SettingsUi.filtering || shownCount > 0

    // While a search is on, the group with the best answer leads and the best row leads
    // in each group. Done when the results settle, never letter by letter.
    function arrange() {
        const ranked = SettingsUi.searching
        const groups = []
        for (const child of body.children)
            groups.push(child)
        for (const group of groups) {
            if (group.isSettingsGroup)
                group.arrange(ranked)
        }
        if (body.natural === null)
            body.natural = groups
        const wanted = ranked ? SettingsUi.ranked(body.natural, g => g.isSettingsGroup && g.shownCount > 0 ? g.best : -1) : body.natural
        SettingsUi.restack(groups, wanted)
        if (!ranked)
            body.natural = null
    }
    // The rows in the order they are shown, for the keyboard to walk.
    function shownRows() {
        const out = []
        for (const group of body.children) {
            if (!group.isSettingsGroup || group.shownCount === 0)
                continue
            for (const row of group.rows) {
                if (row.isSettingRow && row.shown)
                    out.push(row)
            }
        }
        return out
    }
    Connections {
        target: SettingsUi
        // Once every row has read the new words: the scores are bindings of their own.
        function onRankSerialChanged() {
            Qt.callLater(section.arrange)
        }
        function onSearchingChanged() {
            Qt.callLater(section.arrange)
        }
    }
    // A section built while a search is on comes in already in order.
    Component.onCompleted: {
        if (SettingsUi.searching)
            Qt.callLater(section.arrange)
    }

    // The rows here that differ from their default and can be put back from this page:
    // on the page now, with a value the row keeps itself.
    function resettableRows() {
        const out = []
        for (const child of body.children) {
            if (!child.isSettingsGroup)
                continue
            const rows = child.rows
            for (let i = 0; i < rows.length; i++) {
                const row = rows[i]
                if (row.isSettingRow && row.changed && row.present && !row.locked && row.watched)
                    out.push(row)
            }
        }
        return out
    }

    // Every changed row back to its default at once, with one Undo for all of them.
    function resetAll() {
        const rows = resettableRows()
        if (rows.length === 0)
            return
        const before = rows.map(row => ({ row: row, values: row.settingKeys.map(key => row.store[key]) }))
        for (const row of rows)
            row.resetToDefault()
        SettingsUi.offerUndo(rows.length === 1 ? qsTr("%1 is back to its default").arg(rows[0].label)
                                               : qsTr("%1 settings in %2 are back to their defaults").arg(rows.length).arg(section.title),
                             () => {
                                 for (const one of before)
                                     one.row.putBack(one.values)
                             })
    }

    width: parent ? parent.width : 0
    spacing: 32

    Column {
        width: parent.width
        spacing: 10

        Item {
            width: parent.width
            height: heading.height

            Label {
                id: heading
                width: Math.min(implicitWidth, parent.width - tally.width - 16)
                text: section.title
                role: "hero"
                // A long name is set smaller before any of it is cut.
                font.pixelSize: 46
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 28
                lineHeight: 0.9
                Accessible.role: Accessible.Heading
            }
            // What the filter left, or how many of the section's values are not the default.
            Label {
                id: tally
                anchors.right: resetAll.visible ? resetAll.left : parent.right
                anchors.rightMargin: resetAll.visible ? 10 : 0
                anchors.baseline: heading.baseline
                text: SettingsUi.filtering ? (section.shownCount === 1 ? qsTr("1 match") : qsTr("%1 matches").arg(section.shownCount))
                    : section.changedCount === 1 ? qsTr("1 changed") : section.changedCount > 1 ? qsTr("%1 changed").arg(section.changedCount) : ""
                role: "meta"
                color: section.changedCount > 0 && !SettingsUi.filtering ? Theme.accentText : Theme.textDim
            }
            Button {
                id: resetAll
                objectName: "resetSection-" + section.title
                visible: section.changedCount > 0 && !SettingsUi.filtering
                anchors.right: parent.right
                anchors.verticalCenter: tally.verticalCenter
                size: "sm"
                variant: "ghost"
                iconName: "rotate-ccw"
                text: qsTr("Reset")
                tip: qsTr("Put every changed setting in %1 back to its default. You can undo it.").arg(section.title)
                onClicked: section.resetAll()
            }
        }
        Label {
            visible: section.intro.length > 0 && !SettingsUi.filtering
            width: Math.min(parent.width, 560)
            text: section.intro
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    Item {
        id: factSlot
        // Not by its height: hidden, a grid of facts has none, and would wait for this for good. A column leaves out
        // what has no height by itself.
        visible: !SettingsUi.filtering
        width: parent.width
        height: childrenRect.height
    }

    Column {
        id: body
        // The order the groups were written in, while a search has them in another.
        property var natural: null
        width: parent.width
        spacing: 40
    }
}
