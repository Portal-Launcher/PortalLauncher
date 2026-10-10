import QtQuick
import Portal

// A card of related settings with an optional title above it. Hides itself
// when a search leaves none of its rows standing, or when all of its rows are
// advanced ones and Advanced settings is off.
Column {
    id: group

    property string title: ""
    property string caption: ""
    default property alias rows: inner.data

    readonly property bool isSettingsGroup: true
    readonly property int shownCount: {
        let n = 0
        for (const child of inner.children) {
            if (child.isSettingRow && child.shown)
                n++
        }
        return n
    }
    readonly property int changedCount: {
        let n = 0
        for (const child of inner.children) {
            if (child.isSettingRow && child.changed)
                n++
        }
        return n
    }

    // Stays until the last row has finished leaving, so a group of advanced rows closes with them.
    readonly property bool live: {
        for (const child of inner.children) {
            if (child.isSettingRow && child.reveal > 0)
                return true
        }
        return false
    }

    width: parent ? parent.width : 0
    spacing: 8
    visible: live
    opacity: shownCount > 0 ? 1 : 0

    Behavior on opacity {
        enabled: SettingsUi.revealing
        NumberAnimation { duration: Theme.normal }
    }

    Column {
        visible: group.title.length > 0
        x: 4
        width: parent.width - 8
        spacing: 2

        Label {
            width: parent.width
            text: group.title
            role: "strong"
        }
        Label {
            visible: group.caption.length > 0
            width: parent.width
            text: group.caption
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    Panel {
        width: parent.width
        height: inner.height

        Column {
            id: inner
            width: parent.width

            readonly property Item firstShown: {
                for (const child of children) {
                    if (child.isSettingRow && child.shown)
                        return child
                }
                return null
            }
        }
    }
}
