import QtQuick
import QtQuick.Templates as T
import Portal

// Minecraft's own settings for one instance, straight from its options.txt.
// Every change is written as it is made. While the game is open the file is
// the game's to write, so everything here only shows.
Dialog {
    id: dialog

    // InstanceOptions
    property var options: null
    property string instanceName: ""
    // The row a problem belongs to, and what it is.
    property string problemKey: ""
    property string problem: ""

    readonly property bool editable: options !== null && options.state === "ready" && !options.locked

    function show(name) {
        instanceName = name
        problem = ""
        problemKey = ""
        search.text = ""
        options.reread()
        open()
    }

    // True when the value is on its way into the file.
    function save(key, value) {
        const wrong = options.set(key, value)
        problem = wrong
        problemKey = wrong.length > 0 ? key : ""
        return wrong.length === 0
    }

    objectName: "optionsDialog"
    width: Math.min(720, (parent ? parent.width : 720) - 48)
    title: qsTr("Game options")
    subtitle: qsTr("What %1 keeps in options.txt. Changes are saved as you make them.").arg(instanceName)
    onOpened: search.forceActiveFocus()
    onClosed: if (options) options.query = ""

    SearchField {
        id: search
        objectName: "optionsSearch"
        width: parent.width
        placeholderText: qsTr("Search settings, keys and values")
        onTextChanged: if (dialog.options) dialog.options.query = text
    }

    SettingsNote {
        objectName: "optionsLocked"
        visible: dialog.options !== null && dialog.options.locked
        width: parent.width
        tone: "warning"
        text: qsTr("The game is open, and it writes this file when it closes. Close it to change anything here.")
    }

    Item {
        width: parent.width
        height: Math.max(160, Math.min(480, dialog.parent ? dialog.parent.height - 330 : 480))

        Label {
            visible: list.count === 0 && dialog.options !== null && dialog.options.state.length > 0
            anchors.centerIn: parent
            width: Math.min(400, parent.width)
            horizontalAlignment: Text.AlignHCenter
            text: dialog.options === null ? ""
                : dialog.options.state === "missing" ? qsTr("There is no options.txt yet. Minecraft makes it the first time it runs: start the game once, close it, and its settings are here.")
                : dialog.options.state === "unreadable" ? qsTr("options.txt could not be read.")
                : search.text.length > 0 ? qsTr("Nothing here matches that.")
                : qsTr("options.txt has no settings in it.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        ListView {
            id: list
            objectName: "optionsList"
            anchors.fill: parent
            clip: true
            model: dialog.options !== null && dialog.visible ? dialog.options.rows : null
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 200
            activeFocusOnTab: false
            // The arrows go from control to control in the rows, not to the list's own current row.
            keyNavigationEnabled: false

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Game options")

            SmoothWheel {
                flickable: list
            }
            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            section.property: "group"
            section.delegate: Item {
                required property string section

                width: list.width - 14
                height: 38

                Label {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    text: parent.section
                    role: "caption"
                    color: Theme.textMuted
                }
            }

            delegate: Item {
                id: line

                required property int index
                required property string key
                required property string title
                required property string kind
                required property string value
                required property string shown
                required property string text
                required property double number
                required property double from
                required property double to
                required property double stepSize
                required property var choices
                required property string clash

                readonly property string note: dialog.problemKey === key ? dialog.problem
                                              : clash.length > 0 ? qsTr("Also used by %1").arg(clash) : ""

                width: list.width - 14
                height: Math.max(44, words.height + 16)

                Rectangle {
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                Column {
                    id: words
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - control.width - 16
                    spacing: 2

                    Label {
                        width: parent.width
                        text: line.title
                        // A long name of a setting is read whole, on a second line.
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                    }
                    Label {
                        visible: line.note.length > 0
                        width: parent.width
                        text: line.note
                        role: "small"
                        color: dialog.problemKey === line.key ? Theme.danger : Theme.warning
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Loader {
                    id: control
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: dialog.editable
                    sourceComponent: line.kind === "toggle" ? toggleControl
                                   : line.kind === "slider" ? sliderControl
                                   : line.kind === "choice" ? choiceControl
                                   : line.kind === "key" ? keyControl : fieldControl
                }

                Component {
                    id: toggleControl

                    Switch {
                        quiet: true
                        checked: line.value === "true"
                        onToggled: {
                            dialog.save(line.key, checked ? "true" : "false")
                            checked = Qt.binding(() => line.value === "true")
                        }
                        Accessible.name: line.title
                    }
                }

                Component {
                    id: sliderControl

                    Row {
                        spacing: 10

                        Slider {
                            id: slide
                            width: 170
                            anchors.verticalCenter: parent.verticalCenter
                            from: line.from
                            to: line.to
                            stepSize: line.stepSize
                            snapMode: T.Slider.SnapAlways
                            value: line.number

                            // Dragging only shows; letting go saves. The arrow keys save each step.
                            function settle() {
                                if (Math.abs(value - line.number) > 0.0001)
                                    dialog.save(line.key, String(Math.round(value * 100) / 100))
                                value = Qt.binding(() => line.number)
                            }
                            onPressedChanged: if (!pressed) settle()
                            onMoved: if (!pressed) settle()
                            Accessible.name: line.title
                        }
                        Label {
                            width: 84
                            anchors.verticalCenter: parent.verticalCenter
                            horizontalAlignment: Text.AlignRight
                            text: slide.pressed ? dialog.options.sliderWords(line.key, Math.round(slide.value * 100) / 100) : line.shown
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                    }
                }

                Component {
                    id: choiceControl

                    Select {
                        width: 200
                        model: line.choices.map(c => c.label)
                        currentIndex: line.choices.findIndex(c => c.value === line.value)
                        onActivated: index => {
                            dialog.save(line.key, line.choices[index].value)
                            currentIndex = Qt.binding(() => line.choices.findIndex(c => c.value === line.value))
                        }
                        Accessible.name: line.title
                    }
                }

                Component {
                    id: keyControl

                    Row {
                        spacing: 4

                        OptionKeyButton {
                            width: 190
                            options: dialog.options
                            optionKey: line.key
                            shown: line.shown
                            label: line.title
                            onPicked: name => dialog.save(line.key, name)
                        }
                        IconButton {
                            objectName: "optionKeyClear-" + line.key
                            enabled: line.value !== dialog.options.unbound(line.key)
                            iconName: "x"
                            iconSize: 14
                            // Named for its row: a screen reader going down the list hears which key it clears.
                            tip: qsTr("Leave %1 without a key").arg(line.title)
                            onClicked: dialog.save(line.key, dialog.options.unbound(line.key))
                        }
                    }
                }

                Component {
                    id: fieldControl

                    TextField {
                        width: line.kind === "number" ? 110 : 264
                        font.family: line.kind === "list" ? Theme.fontMono : Theme.fontUi
                        font.pixelSize: line.kind === "list" ? 12 : 13
                        horizontalAlignment: line.kind === "number" ? TextInput.AlignRight : TextInput.AlignLeft
                        text: line.text
                        placeholderText: qsTr("Empty")
                        invalid: dialog.problemKey === line.key
                        onTextEdited: if (dialog.problemKey === line.key) dialog.problemKey = ""
                        onEditingFinished: {
                            // What was typed stays to be put right when it cannot be used.
                            if (text === line.text || dialog.save(line.key, text))
                                text = Qt.binding(() => line.text)
                        }
                        Accessible.name: line.title
                    }
                }
            }
        }
    }

    actions: [
        Button {
            objectName: "optionsUndo"
            visible: dialog.options !== null && dialog.options.canUndo
            variant: "ghost"
            iconName: "undo-2"
            text: qsTr("Undo last change")
            onClicked: {
                dialog.problemKey = ""
                dialog.options.undo()
            }
        },
        Button {
            visible: dialog.options !== null && dialog.options.state === "ready"
            variant: "ghost"
            iconName: "file-text"
            text: qsTr("Open the file")
            onClicked: dialog.options.openFile()
        },
        Button {
            objectName: "optionsDone"
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
