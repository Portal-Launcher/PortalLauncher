import QtQuick
import Portal
import Portal.Backend

// A look that is passed on. One way round it shows a theme somebody shared, drawn
// small and listed value by value, before anything changes. The other way round it
// asks for a name and saves the look in use as one small file.
Dialog {
    id: dialog

    // "use" or "save"
    property string mode: "use"
    // The theme being looked at: { name, author, theme, accent, scale }.
    property var theme: ({})
    property string problem: ""

    readonly property bool preview: mode === "use"
    readonly property int offeredScale: theme.scale ?? 0
    // A size is only worth asking about when the theme has one and it is another than now.
    readonly property bool sizeDiffers: offeredScale > 0 && offeredScale !== Settings.uiScale
    readonly property string lookName: theme.theme === "light" ? qsTr("Light") : theme.theme === "system" ? qsTr("Match system") : qsTr("Dark")
    // "Match system" is drawn as whatever the system is right now.
    readonly property string drawnLook: theme.theme === "light" || (theme.theme === "system" && !Settings.dark) ? "light" : "dark"

    function showTheme(offered) {
        mode = "use"
        theme = offered
        problem = ""
        withSize.checked = false
        open()
    }

    function showSave() {
        mode = "save"
        problem = ""
        themeName.text = qsTr("My look")
        themeAuthor.text = ""
        saveSize.checked = false
        open()
        themeName.forceActiveFocus()
        themeName.selectAll()
    }

    // One value of the theme: what it is, what it is set to, and a swatch for a color.
    component Fact: Row {
        property string label
        property string value
        default property alias extra: slot.data

        width: parent ? parent.width : 0
        spacing: 12

        Label {
            width: 120
            text: parent.label
            color: Theme.textMuted
        }
        Label {
            text: parent.value
            tabular: true
        }
        Row {
            id: slot
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    objectName: "themeDialog"
    width: Math.min(460, (parent ? parent.width : 460) - 48)
    title: preview ? (theme.name ?? "") : qsTr("Save this look")
    subtitle: preview ? (String(theme.author ?? "").length > 0 ? qsTr("By %1").arg(theme.author) : qsTr("Nothing changes until you choose to use it."))
                    : qsTr("One small file with the look, the accent color and a name. Anyone with Portal can open it.")
    dismissable: !ThemeShare.busy

    // Whatever was read is only kept while it is looked at.
    onClosed: {
        if (preview)
            ThemeShare.forget()
    }

    Column {
        visible: dialog.preview
        width: parent.width
        spacing: 16

        // The same drawing the theme tiles use, in the look and accent of the file.
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 288)
            height: Math.round((width - 8) * 0.62) + 8
            radius: Theme.radius + 2
            color: "transparent"
            border.width: 1
            border.color: Theme.line

            Item {
                anchors.fill: parent
                anchors.margins: 4
                clip: true

                SettingsMiniApp {
                    width: parent.width
                    height: parent.height
                    look: dialog.drawnLook
                    accent: dialog.theme.accent ?? Theme.accent
                }
            }
        }

        Column {
            width: parent.width
            spacing: 8

            Fact {
                label: qsTr("Look")
                value: dialog.lookName
            }
            Fact {
                label: qsTr("Accent color")
                value: String(dialog.theme.accent ?? "").toLowerCase()

                Rectangle {
                    width: 14
                    height: 14
                    radius: 7
                    color: dialog.theme.accent ?? Theme.accent
                }
            }
            Fact {
                visible: dialog.offeredScale > 0
                label: qsTr("Interface size")
                value: dialog.offeredScale + "%"
            }
        }

        CheckBox {
            id: withSize
            objectName: "themeWithSize"
            visible: dialog.sizeDiffers
            text: qsTr("Also use its interface size")
        }
        Label {
            visible: dialog.sizeDiffers && withSize.checked
            width: parent.width
            text: qsTr("The size changes when Portal starts again. Yours is %1% now.").arg(Settings.uiScale)
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    Column {
        visible: !dialog.preview
        width: parent.width
        spacing: 14

        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Name")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: themeName
                objectName: "themeName"
                width: parent.width
                maximumLength: 60
                enabled: !ThemeShare.busy
                invalid: text.trim().length === 0
                Accessible.name: qsTr("Name")
                onAccepted: saveButton.click()
            }
        }
        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Made by")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: themeAuthor
                width: parent.width
                maximumLength: 60
                enabled: !ThemeShare.busy
                placeholderText: qsTr("Optional")
                Accessible.name: qsTr("Made by")
                onAccepted: saveButton.click()
            }
        }
        CheckBox {
            id: saveSize
            enabled: !ThemeShare.busy
            text: qsTr("Include the interface size (%1%)").arg(Settings.uiScale)
        }
    }

    Label {
        objectName: "themeProblem"
        visible: dialog.problem.length > 0
        width: parent.width
        text: dialog.problem
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            variant: "ghost"
            text: qsTr("Cancel")
            enabled: !ThemeShare.busy
            onClicked: dialog.close()
        },
        Button {
            objectName: "themeUse"
            visible: dialog.preview
            variant: "primary"
            text: qsTr("Use this theme")
            onClicked: {
                ThemeShare.apply(dialog.sizeDiffers && withSize.checked)
                dialog.close()
            }
        },
        Button {
            id: saveButton
            objectName: "themeSave"
            visible: !dialog.preview
            variant: "primary"
            text: qsTr("Choose where to save")
            trailingIconName: "arrow-right"
            enabled: themeName.text.trim().length > 0
            busy: ThemeShare.busy
            onClicked: {
                dialog.problem = ""
                ThemeShare.save(themeName.text, themeAuthor.text, saveSize.checked)
            }
        }
    ]
}
