import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Appearance")
    intro: qsTr("How Portal looks. Everything here changes as you click, so try things.")

    readonly property int accentIndex: {
        for (let i = 0; i < Settings.accentChoices.length; i++) {
            if (Qt.colorEqual(Settings.accentChoices[i].color, Settings.accent))
                return i
        }
        return -1
    }

    // The look as it stands, before the rows that change it.
    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Look")
            value: Settings.theme === "light" ? qsTr("Light") : Settings.theme === "system" ? qsTr("System") : qsTr("Dark")
            detail: Settings.theme === "system" ? (Settings.dark ? qsTr("Dark right now") : qsTr("Light right now")) : ""
        }
        SettingsFact {
            label: qsTr("Accent")
            display: false
            value: pane.accentIndex >= 0 ? Settings.accentChoices[pane.accentIndex].name : qsTr("Your own")
            art: Rectangle {
                width: 22
                height: 22
                radius: 11
                color: Theme.accent
            }
        }
        SettingsFact {
            label: qsTr("Size")
            value: Settings.has.uiScale === true ? Settings.uiScale + "%" : ""
            detail: Settings.restartNeeded ? qsTr("%1% until Portal starts again").arg(Settings.appliedUiScale) : ""
        }
    }

    SettingsGroup {
        title: qsTr("Look")

        SettingRow {
            id: themeRow
            label: qsTr("Theme")
            description: qsTr("Dark is the obsidian look Portal was drawn in. Match system follows Windows as it switches between day and night.")
            keywords: "dark light mode night day system color scheme"
            store: Settings
            settingKey: "theme"
            defaultText: qsTr("Dark")

            below: Row {
                id: tiles
                width: parent.width
                spacing: 14

                readonly property real tileWidth: Math.floor((width - spacing * 2) / 3)

                Repeater {
                    model: [
                        { look: "dark", label: qsTr("Dark"), detail: "" },
                        { look: "light", label: qsTr("Light"), detail: "" },
                        { look: "system", label: qsTr("Match system"), detail: "" }
                    ]

                    SettingsThemeTile {
                        required property var modelData

                        objectName: "theme-" + modelData.look
                        width: tiles.tileWidth
                        look: modelData.look
                        text: modelData.label
                        selected: Settings.theme === modelData.look
                        onClicked: Settings.theme = modelData.look
                    }
                }
            }
        }

        SettingRow {
            label: qsTr("Accent color")
            description: qsTr("The color of the main button, selection and focus. Each one is tuned to sit well on the dark surfaces.")
            keywords: "colour tint highlight violet purple hex custom " + Settings.accentChoices.map(c => c.name).join(" ")
            store: Settings
            settingKey: "accent"
            defaultText: qsTr("Portal violet")

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: accentPicker.currentName
                color: Theme.textMuted
            }

            below: SettingsAccentPicker {
                id: accentPicker
            }
        }

        SettingRow {
            id: scaleRow
            label: qsTr("Interface size")
            description: qsTr("Makes text and controls larger or smaller, from 90 to 125 percent.")
            keywords: "scale zoom dpi big small font size percent"
            present: Settings.has.uiScale === true
            store: Settings
            settingKey: "uiScale"
            defaultText: "100%"

            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: 40
                horizontalAlignment: Text.AlignRight
                text: Settings.uiScale + "%"
                tabular: true
            }
            Slider {
                id: scaleSlider
                objectName: "scaleSlider"
                width: 170
                anchors.verticalCenter: parent.verticalCenter
                from: 90
                to: 125
                stepSize: 5
                snapMode: Slider.SnapAlways
                value: Settings.uiScale
                Accessible.name: scaleRow.label
                onMoved: {
                    const picked = Math.round(value)
                    value = Qt.binding(() => Settings.uiScale)
                    Settings.uiScale = picked
                }
            }

        }

        SettingsToggleRow {
            label: qsTr("Use Windows' own title bar")
            description: qsTr("Off, Portal's top bar is the title bar and has its own window buttons. On, Windows draws its usual title bar above it, which some window tools and themes expect.")
            keywords: "title bar window frame chrome caption native system border"
            store: SettingsUi.more
            settingKey: "systemTitleBar"
            switchName: "systemTitleBarSwitch"
        }

        SettingsToggleRow {
            label: qsTr("Reduce motion")
            description: qsTr("Things appear in place instead of sliding and fading. Easier on the eyes, and on slow graphics chips.")
            keywords: "animation animations transitions accessibility"
            store: Settings
            settingKey: "reduceMotion"
            switchName: "reduceMotionSwitch"
        }
    }

    SettingsGroup {
        title: Settings.has.libraryView === true ? qsTr("Library") : qsTr("Sidebar")
        caption: Settings.has.libraryView === true ? qsTr("How the library looks when you open it. You can still switch views there at any time.") : ""

        SettingsChoiceRow {
            label: qsTr("Show instances as")
            description: qsTr("Cards with cover art, compact tiles that fit a big library on one screen, or a list with a column for each fact.")
            keywords: "grid compact tiles list view layout"
            present: Settings.has.libraryView === true
            store: Settings
            settingKey: "libraryView"
            options: [
                { value: "grid", label: qsTr("Grid"), icon: "layout-grid" },
                { value: "compact", label: qsTr("Compact"), icon: "layout-list" },
                { value: "list", label: qsTr("List"), icon: "list" }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Cover art")
            description: qsTr("Each instance card shows a picture. Turn this off for plain cards that fit more on screen.")
            keywords: "image picture banner cards"
            present: Settings.has.libraryCovers === true
            store: Settings
            settingKey: "libraryCovers"
            dim: Settings.libraryView !== "grid"
        }

        SettingsChoiceRow {
            label: qsTr("Card size")
            description: Settings.libraryView !== "grid" ? qsTr("Only applies to the grid.") : qsTr("Bigger cards show more of the cover. Smaller cards show more instances at once.")
            keywords: "grid cards small medium large"
            present: Settings.has.cardSize === true
            store: Settings
            settingKey: "cardSize"
            dim: Settings.libraryView !== "grid"
            options: [
                { value: "small", label: qsTr("Small") },
                { value: "medium", label: qsTr("Medium") },
                { value: "large", label: qsTr("Large") }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Start with the sidebar collapsed")
            description: qsTr("The sidebar shows only icons until you open it. Ctrl+B toggles it at any time.")
            keywords: "sidebar navigation compact narrow"
            store: Settings
            settingKey: "sidebarCollapsed"
        }
    }
}
