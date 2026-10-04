import QtQuick
import Portal
import Portal.Backend

// Name, marker icon and color for a group. Also where a group gets deleted.
Dialog {
    id: dialog

    property string original: ""
    property string icon: "folder"
    property string color: ""
    property bool creating: false

    signal created(string name)

    title: creating ? qsTr("New group") : qsTr("Edit group")
    subtitle: creating ? qsTr("Groups keep related instances together in your library.") : ""
    width: Math.min(440, parent.width - 48)

    function edit(group) {
        creating = false
        original = group.name
        icon = group.icon
        color = group.color
        nameField.text = group.name
        open()
    }

    function create() {
        creating = true
        original = ""
        icon = "folder"
        color = ""
        nameField.text = ""
        open()
    }

    readonly property string cleanName: nameField.text.trim()
    readonly property bool taken: cleanName !== original && Library.groups.some(g => g.name.toLowerCase() === cleanName.toLowerCase())
    readonly property bool valid: cleanName.length > 0 && !taken

    function submit() {
        if (!valid)
            return
        if (!creating && cleanName !== original)
            Library.renameGroup(original, cleanName)
        Library.setGroupStyle(cleanName, icon, color)
        close()
        if (creating)
            created(cleanName)
    }

    onOpened: {
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    Column {
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Name")
            role: "caption"
            color: Theme.textMuted
        }
        TextField {
            id: nameField
            objectName: "groupName"
            width: parent.width
            placeholderText: qsTr("Survival worlds")
            invalid: dialog.taken
            Keys.onReturnPressed: dialog.submit()
        }
        Label {
            visible: dialog.taken
            text: qsTr("There is already a group with that name.")
            role: "small"
            color: Theme.danger
        }
    }

    Column {
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Marker")
            role: "caption"
            color: Theme.textMuted
        }
        Grid {
            width: parent.width
            columns: Math.floor((width + 4) / 38)
            spacing: 4

            Repeater {
                model: Catalog.groupIcons

                IconButton {
                    required property string modelData
                    extent: 34
                    iconName: modelData
                    iconSize: 16
                    active: dialog.icon === modelData
                    quiet: true
                    iconColor: dialog.icon === modelData ? (dialog.color !== "" ? dialog.color : Theme.text) : hovered ? Theme.text : Theme.textMuted
                    tip: modelData.replace(/-/g, " ")
                    onClicked: dialog.icon = modelData
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Color")
            role: "caption"
            color: Theme.textMuted
        }
        Row {
            spacing: 8

            Repeater {
                model: Catalog.groupColors

                Item {
                    id: swatch

                    required property string modelData
                    readonly property bool chosen: dialog.color === modelData

                    width: 28
                    height: 28
                    activeFocusOnTab: true

                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData === "" ? qsTr("No color") : modelData
                    Accessible.checked: chosen
                    Accessible.onPressAction: dialog.color = swatch.modelData

                    Keys.onSpacePressed: dialog.color = modelData
                    Keys.onReturnPressed: dialog.color = modelData

                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: dialog.color = swatch.modelData
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: 14
                        color: "transparent"
                        border.width: swatch.chosen ? 2 : 0
                        border.color: Theme.text
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 10
                        color: swatch.modelData === "" ? Theme.hover : swatch.modelData
                        border.width: swatch.modelData === "" ? 1 : 0
                        border.color: Theme.lineStrong

                        Icon {
                            visible: swatch.modelData === ""
                            anchors.centerIn: parent
                            name: "slash"
                            size: 11
                            color: Theme.textDim
                        }
                    }
                    FocusRing {
                        visible: swatch.activeFocus
                        ringRadius: 14
                    }
                }
            }
        }
    }

    actions: [
        Button {
            visible: !dialog.creating
            variant: "ghost"
            iconName: "trash-2"
            text: qsTr("Delete group")
            tip: qsTr("Instances stay in your library, ungrouped")
            onClicked: {
                Library.deleteGroup(dialog.original)
                dialog.close()
            }
        },
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "groupConfirm"
            variant: "primary"
            enabled: dialog.valid
            text: dialog.creating ? qsTr("Create group") : qsTr("Save")
            onClicked: dialog.submit()
        }
    ]
}
