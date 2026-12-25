import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    // The backend reads the controllers; a build without it has none to talk about.
    readonly property var pad: {
        try {
            return Gamepad
        } catch (e) {
            return null
        }
    }
    readonly property bool supported: pad !== null && pad.supported === true
    readonly property bool connected: pad !== null && pad.connected === true

    title: qsTr("Controller")
    intro: !supported ? qsTr("Portal cannot read controllers on this system yet. Minecraft itself still can, with a controller mod.")
         : qsTr("Works with Xbox controllers, the Steam Deck's controls, and any controller that Steam presents as an Xbox controller. You can switch between the controller and the mouse or keyboard at any time.")

    readonly property var areas: [
        { title: qsTr("Navigation"), rows: [
            { text: qsTr("Move"), does: qsTr("Left stick or D-pad") },
            { text: qsTr("Choose what is selected"), does: qsTr("A") },
            { text: qsTr("Go back, or close a menu"), does: qsTr("B") },
            { text: qsTr("More actions for what is selected"), does: qsTr("X") },
            { text: qsTr("Search the page"), does: qsTr("Y") },
            { text: qsTr("Search or jump to anything"), does: qsTr("Menu") },
            { text: qsTr("Between the page, the sidebar and the top bar"), does: qsTr("View") }
        ] },
        { title: qsTr("Tabs and scrolling"), rows: [
            { text: qsTr("Next or previous tab, page or section"), does: qsTr("RB and LB") },
            { text: qsTr("Page down or up"), does: qsTr("RT and LT") },
            { text: qsTr("Scroll, or turn a skin"), does: qsTr("Right stick") }
        ] },
        { title: qsTr("Typing"), rows: [
            { text: qsTr("Type the highlighted key"), does: qsTr("A") },
            { text: qsTr("Delete"), does: qsTr("X") },
            { text: qsTr("Space"), does: qsTr("Y") },
            { text: qsTr("Move along the text"), does: qsTr("LB and RB") },
            { text: qsTr("Capitals, and symbols"), does: qsTr("LT and RT") },
            { text: qsTr("Done"), does: qsTr("Menu") }
        ] }
    ]

    SettingsGroup {
        SettingsToggleRow {
            label: qsTr("Use a controller")
            present: pane.supported // only on linux windows
            description: pane.connected ? qsTr("A controller is connected. Turn this off to leave it to the game or to other apps.") : qsTr("No controller is connected right now. Portal notices one as soon as it is plugged in or paired.")
            keywords: "controller gamepad joystick xbox steam deck big picture television tv couch"
            store: Settings
            settingKey: "controller"
            switchName: "controllerSwitch"
        }
    }

    Repeater {
        model: pane.supported ? pane.areas : []

        SettingsGroup {
            id: area

            required property var modelData

            title: modelData.title

            Repeater {
                model: area.modelData.rows

                SettingRow {
                    required property var modelData

                    label: modelData.text
                    searchName: qsTr("Controller buttons")
                    keywords: "controller gamepad button " + modelData.does
                    minimumHeight: 46
                    dim: Settings.controller === false

                    Label {
                        text: modelData.does
                        role: "body"
                        color: Theme.textMuted
                        elide: Text.ElideNone
                    }
                }
            }
        }
    }
}
