import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Shortcuts")
    intro: qsTr("Everything in Portal can be reached from the keyboard. These are the keys worth knowing.")

    // A page that this build does not offer has no key either.
    function offered(row) {
        return row.page === undefined || App.pages.indexOf(row.page) >= 0
    }

    readonly property var areas: [
        { title: qsTr("Getting around"), rows: [
            { text: qsTr("Search or jump to anything"), keys: ["Ctrl+K", "Ctrl+P"] },
            { text: qsTr("Home"), keys: ["Ctrl+1"], page: "home" },
            { text: qsTr("Library"), keys: ["Ctrl+2"], page: "library" },
            { text: qsTr("Discover"), keys: ["Ctrl+3"], page: "discover" },
            { text: qsTr("Wardrobe"), keys: ["Ctrl+4"], page: "wardrobe" },
            { text: qsTr("Friends"), keys: ["Ctrl+5"], page: "friends" },
            { text: qsTr("Settings"), keys: ["Ctrl+,"] },
            { text: qsTr("Back to the previous page"), keys: ["Alt+Left"] },
            { text: qsTr("Forward again"), keys: ["Alt+Right"] },
            { text: qsTr("Show or hide the sidebar"), keys: ["Ctrl+B"] }
        ] },
        { title: qsTr("In the library"), rows: [
            { text: qsTr("Filter instances"), keys: ["Ctrl+F"] },
            { text: qsTr("Move between instances"), keys: ["Arrows"] },
            { text: qsTr("Play the selected instance"), keys: ["Enter"] },
            { text: qsTr("Open the selected instance"), keys: ["Space", "Ctrl+Enter"] },
            { text: qsTr("More actions for the selected instance"), keys: ["Menu"] },
            { text: qsTr("New instance"), keys: ["Ctrl+N"] }
        ] },
        { title: qsTr("In settings"), rows: [
            { text: qsTr("Search settings"), keys: ["Ctrl+F"] },
            { text: qsTr("Take back the last risky change"), keys: ["Ctrl+Z"] },
            { text: qsTr("Clear the search"), keys: ["Esc"] }
        ] },
        { title: qsTr("Everywhere"), rows: [
            { text: qsTr("Move to the next control"), keys: ["Tab"] },
            { text: qsTr("Move to the previous control"), keys: ["Shift+Tab"] },
            { text: qsTr("Press the focused button or flip the focused switch"), keys: ["Space"] },
            { text: qsTr("Close a menu or dialog"), keys: ["Esc"] }
        ] }
    ]

    Repeater {
        model: pane.areas

        SettingsGroup {
            id: area

            required property var modelData

            title: modelData.title

            Repeater {
                model: area.modelData.rows.filter(row => pane.offered(row))

                SettingRow {
                    required property var modelData

                    label: modelData.text
                    searchName: qsTr("Keyboard shortcuts")
                    keywords: "shortcut keyboard key hotkey " + modelData.keys.join(" ")
                    minimumHeight: 46

                    SettingsKeys {
                        combos: modelData.keys
                    }
                }
            }
        }
    }
}
