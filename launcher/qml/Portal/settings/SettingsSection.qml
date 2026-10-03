import QtQuick
import Portal
import Portal.Backend

// One section of the settings page: a heading, a sentence on what lives here,
// a quiet way into the old dialog for the rare expert settings, then groups.
Column {
    id: section

    property string title
    property string intro
    property string legacyPage: ""
    property string legacyLabel: qsTr("Advanced")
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
    spacing: 16

    Item {
        width: parent.width
        height: Math.max(titles.height, advanced.visible ? advanced.height : 0)

        Column {
            id: titles
            width: parent.width - (advanced.visible ? advanced.width + 16 : 0)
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

        Button {
            id: advanced
            visible: section.legacyPage.length > 0 && !SettingsUi.filtering
            anchors.right: parent.right
            y: -2
            variant: "ghost"
            size: "sm"
            text: section.legacyLabel
            trailingIconName: "arrow-up-right"
            tip: qsTr("Rarely needed options, in the classic settings window")
            onClicked: App.openLegacy("settings", section.legacyPage)
        }
    }

    Column {
        id: body
        width: parent.width
        spacing: 20
    }
}
