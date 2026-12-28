import QtQuick
import Portal
import Portal.Backend

SettingsSection {
    id: pane

    title: qsTr("Appearance")
    intro: qsTr("How Portal looks. Changes apply right away.")

    LazyDialog {
        id: prismAsk

        dialog: Dialog {
            id: prismDialog

            property int left: 0

            objectName: "uiStyleDialog"
            title: qsTr("Switch to the Prism style?")
            subtitle: qsTr("Portal restarts in the classic Prism Launcher window. To come back, pick Portal under UI Style in its toolbar.")
            onAboutToShow: left = 15

            Timer {
                interval: 1000
                repeat: true
                running: prismDialog.opened
                onTriggered: {
                    prismDialog.left--
                    if (prismDialog.left <= 0)
                        prismDialog.close()
                }
            }
            actions: [
                Button {
                    objectName: "uiStyleCancel"
                    text: qsTr("Cancel (%1)").arg(prismDialog.left)
                    onClicked: prismDialog.close()
                },
                Button {
                    objectName: "uiStyleConfirm"
                    variant: "primary"
                    text: qsTr("Switch and restart")
                    onClicked: {
                        prismDialog.close()
                        SettingsUi.more.uiStyle = "prism"
                        Settings.restart()
                    }
                }
            ]
        }
    }

    SettingsGroup {
        title: qsTr("Look")

        SettingRow {
            label: qsTr("UI style")
            answers: qsTr("go back to the old look; old interface; classic UI")
            description: qsTr("Portal is the look you see now. Prism is the classic Prism Launcher window. Portal restarts when you switch.")
            keywords: "classic old legacy prism window interface ui style layout"
            store: SettingsUi.more
            settingKey: "uiStyle"
            defaultText: "Portal"
            describe: values => values[0] === "prism" ? "Prism" : "Portal"

            Segmented {
                objectName: "uiStyleChoice"
                options: [{ value: "portal", label: "Portal" }, { value: "prism", label: "Prism" }]
                value: SettingsUi.more ? SettingsUi.more.uiStyle : "portal"
                onPicked: v => {
                    if (v === "prism" && value !== v)
                        prismAsk.open()
                    else
                        SettingsUi.more.uiStyle = v
                }
            }
        }

        SettingRow {
            id: themeRow
            label: qsTr("Theme")
            answers: qsTr("dark mode; light mode; night mode; follow windows dark mode")
            description: (Qt.platform.os === "windows" ? qsTr("Match system follows the light or dark setting in Windows.") : qsTr("Match system follows your system's light or dark setting."))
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
            description: qsTr("The color of buttons, selection and focus. Buttons can be a little darker.")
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
            description: qsTr("Makes text and controls larger or smaller, from 90 to %1 percent, the largest that fits this screen. Larger sizes work well on a TV.").arg(scaleSlider.to)
                + (Settings.restartNeeded ? " " + qsTr("%1% until Portal starts again.").arg(Settings.appliedUiScale) : "")
            keywords: "scale zoom dpi big small font size percent tv television couch steam deck big picture controller"
            present: Settings.has.uiScale === true
            store: Settings
            settingKey: "uiScale"
            defaultText: (Settings.defaults.uiScale || 100) + "%"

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
                to: Settings.largestUiScale !== undefined ? Settings.largestUiScale : 125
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
            present: Qt.platform.os === "windows"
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

        SettingsToggleRow {
            label: qsTr("Snow")
            description: qsTr("It snows on Home, Friends, Statistics and profiles until January 15. Move your mouse through the snow to clear it. The snowflake at the top turns it on and off too.")
            keywords: "snow winter christmas holiday season flakes"
            present: Winter.possible
            store: Settings
            settingKey: "snow"
            switchName: "snowSwitch"
        }
    }

    // A theme is looked at before it is used, in a dialog that is only made when one is opened.
    Loader {
        id: themeDialog

        property var then: null

        function run(action) {
            if (item) {
                action(item)
            } else {
                then = action
                active = true
            }
        }

        active: false
        source: active ? "SettingsThemeDialog.qml" : ""
        onLoaded: {
            if (then)
                then(item)
            then = null
        }
    }

    Connections {
        target: ThemeShare

        function onOfferedChanged() {
            const offered = ThemeShare.offered
            if (offered.name !== undefined)
                themeDialog.run(dialog => dialog.showTheme(offered))
        }
        function onApplied(name) {
            SettingsUi.offerUndo(qsTr("Using %1").arg(name), () => ThemeShare.undo())
        }
        function onSaved(file) {
            if (themeDialog.item)
                themeDialog.item.close()
            App.toast("success", qsTr("Theme saved"), file)
        }
        function onRefused(problem) {
            // Said where the person is looking: in the dialog while it is open, else as a note.
            if (themeDialog.item && themeDialog.item.visible)
                themeDialog.item.problem = problem
            else
                App.toast("error", qsTr("This theme cannot be used"), problem)
        }
    }

    SettingsGroup {
        title: qsTr("Themes")
        caption: qsTr("A theme is one small file with a look, an accent color and a name.")

        SettingRow {
            label: qsTr("Open a theme")
            answers: qsTr("import a theme; install a theme; use a theme file")
            description: qsTr("Open a theme someone shared with you. You can preview it first and undo it afterwards.")
            keywords: "theme import load file portaltheme"
            iconName: "palette"

            Spinner {
                anchors.verticalCenter: parent.verticalCenter
                visible: ThemeShare.busy
                size: 16
            }
            Button {
                objectName: "themeChooseFolder"
                anchors.verticalCenter: parent.verticalCenter
                variant: "ghost"
                text: qsTr("Choose a folder")
                enabled: !ThemeShare.busy
                onClicked: ThemeShare.chooseFolder()
            }
            Button {
                objectName: "themeChooseFile"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Choose a file")
                enabled: !ThemeShare.busy
                onClicked: ThemeShare.chooseFile()
            }
        }

        SettingRow {
            label: qsTr("Share this look")
            answers: qsTr("export my theme; save my theme; send my theme to a friend")
            description: qsTr("Saves the look and accent color you use now as a file you can send to someone.")
            keywords: "theme export save share file portaltheme"
            iconName: "share-2"

            Button {
                objectName: "themeSaveAs"
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Save as a file")
                onClicked: themeDialog.run(dialog => dialog.showSave())
            }
        }
    }

    SettingsGroup {
        title: Settings.has.libraryView === true ? qsTr("Library") : qsTr("Sidebar")
        caption: Settings.has.libraryView === true ? qsTr("How the library looks when you open it. You can still switch views there at any time.") : ""

        SettingsChoiceRow {
            label: qsTr("Show instances as")
            description: qsTr("Cards with cover art, compact tiles that fit a big library on one screen, or a list with columns.")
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
            label: qsTr("Start with the sidebar collapsed")
            description: qsTr("The sidebar shows only icons until you open it.")
            keywords: "sidebar navigation compact narrow"
            store: Settings
            settingKey: "sidebarCollapsed"
        }
    }
}
