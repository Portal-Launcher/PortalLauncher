import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The settings of every mod in one instance, out of their own files. The mods stand on the
// left; a search goes through all of them at once. Every change is in its file as it is made,
// and nothing else in that file moves.
Dialog {
    id: dialog

    // InstanceModSettings
    property var settings: null
    property string instanceName: ""
    // The row a problem belongs to, and what it is. The key is the file and the setting.
    property string problemKey: ""
    property string problem: ""

    readonly property bool editable: settings !== null && settings.state === "ready" && !settings.locked
    readonly property bool everywhere: settings !== null && (settings.query.length > 0 || settings.onlyChanged)
    // Too narrow for two columns: the mods are chosen from a list that opens.
    readonly property bool wide: width > 700
    readonly property real bodyHeight: Math.max(220, Math.min(540, roomHigh - 310))

    function show(name, modId) {
        instanceName = name
        problemKey = ""
        problem = ""
        search.text = ""
        settings.query = ""
        settings.onlyChanged = false
        settings.open(modId || "")
        open()
    }

    function answer(file, key, wrong) {
        problem = wrong
        problemKey = wrong.length > 0 ? file + "/" + key : ""
        return wrong.length === 0
    }

    objectName: "modSettingsDialog"
    width: Math.min(980, roomWide - 48)
    title: qsTr("Mod settings")
    subtitle: instanceName
    onOpened: search.forceActiveFocus()
    onClosed: if (settings) settings.close()

    Connections {
        target: dialog.visible ? dialog.settings : null
        function onFailed(problem) { App.toast("error", qsTr("The setting was not saved"), problem) }
        // Another mod or another search starts at its top.
        function onOwnerChanged() { list.positionViewAtBeginning() }
        function onLockedChanged() { dialog.problemKey = "" }
        function onQueryChanged() { list.positionViewAtBeginning() }
        function onOnlyChangedChanged() { list.positionViewAtBeginning() }
    }

    Item {
        width: parent.width
        height: search.height

        SearchField {
            id: search
            objectName: "modSettingsSearch"
            width: parent.width - changedChip.width - 10
            placeholderText: qsTr("Search the settings of all mods")
            onTextChanged: wait.restart()

            // A big pack has tens of thousands of settings; they are gone through once per pause.
            Timer {
                id: wait
                interval: 120
                onTriggered: if (dialog.settings) dialog.settings.query = search.text
            }
        }
        Chip {
            id: changedChip
            objectName: "modSettingsChanged"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            quiet: true
            text: qsTr("Changed")
            count: dialog.settings ? dialog.settings.changed : 0
            enabled: count > 0 || checked
            checked: dialog.settings !== null && dialog.settings.onlyChanged
            onClicked: {
                dialog.settings.onlyChanged = checked
                checked = Qt.binding(() => dialog.settings !== null && dialog.settings.onlyChanged)
            }
        }
    }

    SettingsNote {
        objectName: "modSettingsLocked"
        visible: dialog.settings !== null && dialog.settings.locked
        width: parent.width
        tone: "warning"
        text: qsTr("Close the game to change these. Many mods write their settings when it closes.")
    }

    Select {
        objectName: "modSettingsPick"
        visible: !dialog.wide && dialog.settings !== null && dialog.settings.owners.length > 0
        enabled: !dialog.everywhere
        width: parent.width
        model: dialog.settings ? dialog.settings.owners.map(o => o.name) : []
        currentIndex: dialog.settings ? dialog.settings.owners.findIndex(o => o.id === dialog.settings.owner) : -1
        onActivated: index => {
            dialog.settings.owner = dialog.settings.owners[index].id
            currentIndex = Qt.binding(() => dialog.settings.owners.findIndex(o => o.id === dialog.settings.owner))
        }
        Accessible.name: qsTr("Mod")
    }

    Item {
        width: parent.width
        height: dialog.bodyHeight

        ListView {
            id: owners
            objectName: "modSettingsOwners"
            visible: dialog.wide && count > 0
            width: 228
            height: parent.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: dialog.settings !== null && dialog.visible ? dialog.settings.owners : []
            highlightFollowsCurrentItem: false
            activeFocusOnTab: true
            keyNavigationEnabled: false
            // Opened for one mod, that one is in sight. There is nothing to scroll before the rows are laid out.
            readonly property string open: dialog.settings ? dialog.settings.owner : ""
            onOpenChanged: Qt.callLater(showOpen)
            onCountChanged: Qt.callLater(showOpen)

            function openIndex() {
                return model.findIndex(o => o.id === open)
            }

            function showOpen() {
                const at = openIndex()
                if (at < 0)
                    return
                forceLayout()
                positionViewAtIndex(at, ListView.Contain)
            }

            function pick(index) {
                if (index < 0 || index >= count)
                    return
                search.text = ""
                dialog.settings.query = ""
                dialog.settings.onlyChanged = false
                dialog.settings.owner = dialog.settings.owners[index].id
            }
            Keys.onUpPressed: pick(openIndex() - 1)
            Keys.onDownPressed: pick(openIndex() + 1)

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Mods")

            SmoothWheel {
                flickable: owners
            }
            ScrollBar.vertical: ScrollBar {}

            FocusRing {
                visible: owners.activeFocus
                ringRadius: Theme.radius
            }

            delegate: Item {
                id: owner

                required property int index
                required property var modelData
                readonly property int changed: dialog.settings !== null && dialog.settings.changed > 0 ? dialog.settings.changedIn(modelData.id) : 0
                readonly property bool current: !dialog.everywhere && dialog.settings !== null && modelData.id === dialog.settings.owner

                width: owners.width - 10
                height: 34

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.name
                Accessible.selected: current
                Accessible.onPressAction: owners.pick(index)

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radius
                    color: owner.current ? Theme.pressed : spot.hovered ? Theme.hover : "transparent"
                }
                Label {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20 - (tally.visible ? tally.width + 8 : 0)
                    text: owner.modelData.name
                    color: owner.current || spot.hovered ? Theme.text : Theme.textMuted
                }
                Label {
                    id: tally
                    visible: owner.changed > 0
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: owner.changed
                    role: "small"
                    tabular: true
                    color: Theme.accentText
                    Accessible.name: qsTr("%Ln changed", "", owner.changed)
                }
                HoverHandler {
                    id: spot
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: owners.pick(owner.index)
                }
            }
        }

        Item {
            anchors.right: parent.right
            width: parent.width - (owners.visible ? owners.width + 20 : 0)
            height: parent.height

            Spinner {
                anchors.centerIn: parent
                visible: dialog.settings !== null && dialog.settings.state === "reading"
            }
            Label {
                objectName: "modSettingsEmpty"
                visible: list.count === 0 && dialog.settings !== null && (dialog.settings.state === "ready" || dialog.settings.state === "none")
                anchors.centerIn: parent
                width: Math.min(380, parent.width)
                horizontalAlignment: Text.AlignHCenter
                text: dialog.settings === null ? ""
                    : dialog.settings.state === "none" ? qsTr("No mod has saved any settings yet. Most do the first time the game runs.")
                    : dialog.settings.query.length > 0 ? qsTr("No settings match your search.")
                    : dialog.settings.onlyChanged ? qsTr("Everything is as it came.")
                    : qsTr("This mod has no settings file. It may make one the next time the game runs.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }

            ListView {
                id: list
                objectName: "modSettingsList"
                anchors.fill: parent
                clip: true
                model: dialog.settings !== null && dialog.visible ? dialog.settings.rows : null
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 200
                activeFocusOnTab: false
                // The arrows go from control to control in the rows, not to the list's own current row.
                keyNavigationEnabled: false

                Accessible.role: Accessible.List
                Accessible.name: qsTr("Mod settings")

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
                        width: parent.width
                        text: parent.section
                        role: "small"
                        font.weight: Font.DemiBold
                        color: Theme.textMuted
                        elide: Text.ElideMiddle
                    }
                }

                footer: Label {
                    visible: dialog.settings !== null && dialog.settings.cut
                    width: list.width - 14
                    height: visible ? 44 : 0
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("There are more. Search for something closer to see them.")
                    role: "small"
                    color: Theme.textDim
                }

                delegate: Item {
                    id: line

                    required property int index
                    required property int file
                    required property string key
                    required property string title
                    required property string kind
                    required property string text
                    required property var from
                    required property var to
                    required property var choices
                    required property string note
                    required property bool changed
                    required property string original

                    readonly property bool wrong: dialog.problemKey === file + "/" + key && key.length > 0
                    // A slider where each step can still be met with the mouse. Its field takes the exact number.
                    readonly property bool slides: kind === "number" && from !== undefined && to !== undefined && to > from && to - from <= 1000

                    function save(value) {
                        return dialog.answer(file, key, dialog.settings.set(file, key, value))
                    }

                    width: list.width - 14
                    height: Math.max(44, words.height + 18)
                    // What was typed goes with the row, and so does what was wrong with it.
                    Component.onDestruction: if (wrong) dialog.problemKey = ""

                    Rectangle {
                        width: parent.width
                        height: 1
                        color: Theme.line
                    }
                    Column {
                        id: words
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - control.width - 16 - 34
                        spacing: 2

                        Label {
                            width: parent.width
                            text: line.title
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                        }
                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: line.wrong ? dialog.problem : line.note
                            role: "small"
                            color: line.wrong ? Theme.danger : Theme.textDim
                            wrapMode: Text.WordWrap
                            maximumLineCount: 3
                            lineHeight: 1.2
                        }
                    }
                    IconButton {
                        objectName: "modSettingReset"
                        visible: line.changed
                        enabled: dialog.editable
                        anchors.right: control.left
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        extent: 28
                        iconName: "rotate-ccw"
                        iconSize: 14
                        tip: line.original
                        onClicked: dialog.answer(line.file, line.key, dialog.settings.reset(line.file, line.key))
                    }
                    Loader {
                        id: control
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        enabled: dialog.editable || line.kind === "file" || line.kind === "other"
                        sourceComponent: line.kind === "toggle" ? toggleControl
                                       : line.kind === "choice" ? choiceControl
                                       : line.kind === "file" || line.kind === "other" ? openControl
                                       : line.slides ? sliderControl : fieldControl
                    }

                    Component {
                        id: toggleControl

                        Switch {
                            quiet: true
                            checked: line.text === "true"
                            onToggled: {
                                line.save(checked ? "true" : "false")
                                checked = Qt.binding(() => line.text === "true")
                            }
                            Accessible.name: line.title
                        }
                    }

                    Component {
                        id: choiceControl

                        Select {
                            width: 190
                            model: line.choices
                            currentIndex: line.choices.indexOf(line.text)
                            onActivated: index => {
                                line.save(line.choices[index])
                                currentIndex = Qt.binding(() => line.choices.indexOf(line.text))
                            }
                            Accessible.name: line.title
                        }
                    }

                    Component {
                        id: openControl

                        Button {
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Open the file")
                            onClicked: dialog.settings.openFile(line.file)
                            Accessible.name: qsTr("Open the file of %1").arg(line.title)
                        }
                    }

                    Component {
                        id: sliderControl

                        Row {
                            spacing: 10

                            Slider {
                                id: slide
                                readonly property bool whole: line.text.indexOf(".") < 0 && line.text.search(/e/i) < 0
                                width: 130
                                anchors.verticalCenter: parent.verticalCenter
                                from: line.from
                                to: line.to
                                stepSize: whole ? 1 : (line.to - line.from) / 100
                                snapMode: T.Slider.SnapAlways
                                value: Number(line.text)

                                function said() {
                                    return whole ? String(Math.round(value)) : String(Number(value.toFixed(4)))
                                }
                                // Dragging only shows; letting go saves. The arrow keys save each step.
                                function settle() {
                                    if (Math.abs(value - Number(line.text)) > stepSize / 2)
                                        line.save(said())
                                    value = Qt.binding(() => Number(line.text))
                                }
                                onPressedChanged: if (!pressed) settle()
                                onMoved: if (!pressed) settle()
                                Accessible.name: line.title
                            }
                            TextField {
                                width: 72
                                anchors.verticalCenter: parent.verticalCenter
                                horizontalAlignment: TextInput.AlignRight
                                text: slide.pressed ? slide.said() : line.text
                                invalid: line.wrong
                                onEditingFinished: {
                                    if (!dialog.editable || text === line.text || line.save(text))
                                        text = Qt.binding(() => slide.pressed ? slide.said() : line.text)
                                }
                                Accessible.name: line.title
                            }
                        }
                    }

                    Component {
                        id: fieldControl

                        TextField {
                            width: line.kind === "number" ? 110 : 250
                            font.family: line.kind === "list" ? Theme.fontMono : Theme.fontUi
                            font.pixelSize: line.kind === "list" ? 12 : 13
                            horizontalAlignment: line.kind === "number" ? TextInput.AlignRight : TextInput.AlignLeft
                            text: line.text
                            placeholderText: qsTr("Empty")
                            // A long one is read from its start.
                            onTextChanged: if (!activeFocus) cursorPosition = 0
                            Component.onCompleted: cursorPosition = 0
                            invalid: line.wrong
                            onTextEdited: if (line.wrong) dialog.problemKey = ""
                            onEditingFinished: {
                                // What was typed stays to be put right when it cannot be used.
                                if (!dialog.editable || text === line.text || line.save(text))
                                    text = Qt.binding(() => line.text)
                            }
                            Accessible.name: line.title
                            Accessible.description: line.kind === "list" ? qsTr("Several, with commas between them") : ""
                        }
                    }
                }
            }
        }
    }

    actions: [
        Button {
            objectName: "modSettingsUndo"
            visible: dialog.settings !== null && dialog.settings.canUndo
            variant: "ghost"
            iconName: "undo-2"
            text: qsTr("Undo last change")
            onClicked: {
                dialog.problemKey = ""
                dialog.settings.undo()
            }
        },
        Button {
            objectName: "modSettingsDone"
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
