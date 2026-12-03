import QtQuick
import Portal

// What the page shows when a search or the Changed filter leaves nothing.
EmptyState {
    id: empty

    signal clearRequested()

    quiet: true
    iconName: SettingsUi.searching ? "search-x" : "rotate-ccw"
    title: SettingsUi.searching ? qsTr("No setting matches \"%1\"").arg(SettingsUi.query.trim()) : qsTr("Everything is at its default")
    detail: SettingsUi.searching ? qsTr("Try another word, such as memory, theme or proxy. Advanced settings are searched too, whether they are switched on or not.")
                                 : qsTr("When you change a setting it shows up here, with a way to put it back.")

    Button {
        iconName: "x"
        text: SettingsUi.searching ? qsTr("Clear search") : qsTr("Show everything")
        onClicked: empty.clearRequested()
    }
}
