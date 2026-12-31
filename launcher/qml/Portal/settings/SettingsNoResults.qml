import QtQuick
import Portal
import Portal.Backend

// What the page shows when a search or the Changed filter leaves nothing. A search
// says what it looked for, and offers the setting nearest to it: the one that
// answers most of the words, or whose name is a couple of letters off.
EmptyState {
    id: empty

    signal clearRequested()
    signal nearestRequested(string label)

    // A guide that answers it, when no setting does.
    readonly property var guide: SettingsUi.searching && Guides.revision >= 0 ? (Guides.find(SettingsUi.settledQuery, 1)[0] ?? null) : null
    readonly property var nearest: SettingsUi.searching ? (SettingsUi.rank.nearest ?? null) : null

    quiet: true
    iconName: SettingsUi.searching ? "search-x" : "rotate-ccw"
    title: SettingsUi.searching ? qsTr("No setting matches \"%1\"").arg(SettingsUi.settledQuery.trim()) : qsTr("Everything is at its default")
    detail: !SettingsUi.searching ? qsTr("When you change a setting it shows up here, with a way to put it back.")
          : empty.nearest ? qsTr("The nearest is %1, under %2. Advanced settings are searched too, whether they are switched on or not.").arg(empty.nearest.label).arg(empty.nearest.section)
          : qsTr("Try another word, such as memory, theme or proxy. Advanced settings are searched too, whether they are switched on or not.")

    Row {
        spacing: 8

        Button {
            objectName: "searchNearest"
            visible: empty.nearest !== null
            variant: "primary"
            iconName: "arrow-right"
            text: empty.nearest ? qsTr("Show %1").arg(empty.nearest.label) : ""
            onClicked: empty.nearestRequested(empty.nearest.label)
        }
        Button {
            objectName: "searchGuide"
            visible: empty.guide !== null
            variant: empty.nearest === null ? "primary" : "secondary"
            iconName: "book-open"
            text: empty.guide ? qsTr("Read: %1").arg(empty.guide.part || empty.guide.title) : ""
            Accessible.name: empty.guide ? qsTr("Read the guide %1 in your browser").arg(empty.guide.title) : ""
            onClicked: Guides.open(empty.guide.slug, empty.guide.at)
        }
        Button {
            iconName: "x"
            text: SettingsUi.searching ? qsTr("Clear search") : qsTr("Show everything")
            onClicked: empty.clearRequested()
        }
    }
}
