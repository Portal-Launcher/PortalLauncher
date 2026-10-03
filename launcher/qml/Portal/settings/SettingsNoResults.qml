import QtQuick
import Portal
import Portal.Backend

// What the page shows when a search or the Changed filter leaves nothing.
EmptyState {
    id: empty

    signal clearRequested()

    iconName: SettingsUi.searching ? "search-x" : "rotate-ccw"
    title: SettingsUi.searching ? qsTr("No setting matches \"%1\"").arg(SettingsUi.query.trim()) : qsTr("Everything is at its default")
    detail: SettingsUi.searching ? qsTr("Try another word, such as memory, theme or keybinds. Rare expert options live in the classic settings window.")
                                 : qsTr("When you change a setting it shows up here, with a way to put it back.")

    Button {
        iconName: "x"
        text: SettingsUi.searching ? qsTr("Clear search") : qsTr("Show everything")
        onClicked: empty.clearRequested()
    }
    Button {
        visible: SettingsUi.searching
        trailingIconName: "arrow-up-right"
        text: qsTr("Open classic settings")
        onClicked: App.openLegacy("settings", "")
    }
}
