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
    // The instances a new group is made for, so it can say which go in.
    property var joining: []

    signal created(string name)

    // What each marker and color is called, for a tip and a screen reader.
    readonly property var markerNames: ({
        "folder": qsTr("Folder"), "users": qsTr("Friends"), "package": qsTr("Modpack"), "flask-conical": qsTr("Testing"),
        "server": qsTr("Server"), "archive": qsTr("Archive"), "star": qsTr("Favorite"), "heart": qsTr("Heart"),
        "swords": qsTr("Combat"), "pickaxe": qsTr("Mining"), "hammer": qsTr("Building"), "wrench": qsTr("Tech"),
        "rocket": qsTr("Space"), "sparkles": qsTr("Magic"), "gamepad-2": qsTr("Minigames"), "globe": qsTr("Exploring"),
        "castle": qsTr("Castle"), "trees": qsTr("Nature"), "flame": qsTr("Nether"), "snowflake": qsTr("Winter"),
        "skull": qsTr("Hardcore"), "ghost": qsTr("Spooky"), "zap": qsTr("Quick"), "music": qsTr("Music"),
        "book-open": qsTr("Story"), "camera": qsTr("Screenshots"), "trophy": qsTr("Challenge"), "bug": qsTr("Bugs")
    })
    readonly property var colorNames: ({
        "": qsTr("No color"), "#ff4fd8": qsTr("Pink"), "#b46cff": qsTr("Violet"), "#6cb8ff": qsTr("Blue"),
        "#2fe07a": qsTr("Green"), "#ffb84d": qsTr("Amber"), "#ff5d7c": qsTr("Red"), "#8a7fa3": qsTr("Slate")
    })

    title: creating ? qsTr("New group") : qsTr("Edit group")
    // Who goes in, by name: two named, the rest counted.
    subtitle: {
        if (!creating || joining.length === 0)
            return ""
        const names = joining.slice(0, 2).map(i => i.name)
        if (joining.length === 1)
            return qsTr("%1 will be added.").arg(names[0])
        if (joining.length === 2)
            return qsTr("%1 and %2 will be added.").arg(names[0]).arg(names[1])
        return qsTr("%1, %2 and %3 more will be added.").arg(names[0]).arg(names[1]).arg(joining.length - 2)
    }
    width: Math.min(440, roomWide - 48)

    function edit(group) {
        creating = false
        joining = []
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
    readonly property bool taken: cleanName !== original && Library.groups.some(g => g.name !== original && g.name.toLowerCase() === cleanName.toLowerCase())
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
                    tip: dialog.markerNames[modelData] || ""
                    Accessible.name: dialog.markerNames[modelData] || modelData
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
                    Accessible.name: dialog.colorNames[modelData] || modelData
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
            text: dialog.creating ? qsTr("Create") : qsTr("Save")
            onClicked: dialog.submit()
        }
    ]
}
