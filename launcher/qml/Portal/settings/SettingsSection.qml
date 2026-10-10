import QtQuick
import Portal

// One section of the settings page: a heading, a sentence on what lives here,
// then groups of rows.
Column {
    id: section

    property string title
    property string intro
    default property alias content: body.data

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

    width: parent ? parent.width : 0
    spacing: 22

    Column {
        width: parent.width
        spacing: 5

        Label {
            width: parent.width
            text: section.title
            role: "heading"
            Accessible.role: Accessible.Heading
        }
        Label {
            visible: section.intro.length > 0 && !SettingsUi.filtering
            width: parent.width
            text: section.intro
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    Column {
        id: body
        width: parent.width
        spacing: 20
    }
}
