import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Name, marker icon and color for a group. Also where a group gets deleted.
Dialog {
    id: dialog

    property string original: ""
    property string icon: "folder"
    property string color: ""
    property bool creating: false
    // The instances a new group is made for, so it can say which go in.
    property var joining: []
    // Without any the dialog asks, because a group is only kept while something is in it: the ids ticked so far.
    property bool choosing: false
    property var chosen: []
    property string filter: ""
    readonly property var offered: {
        if (!choosing)
            return []
        const word = filter.trim().toLowerCase()
        return Library.all.filter(i => word.length === 0 || i.name.toLowerCase().indexOf(word) >= 0).sort((a, b) => a.name.localeCompare(b.name))
    }
    function toggle(instance) {
        if (instance)
            chosen = chosen.indexOf(instance.instanceId) >= 0 ? chosen.filter(id => id !== instance.instanceId) : chosen.concat([instance.instanceId])
    }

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
        if (creating && choosing)
            return qsTr("A group needs at least one instance in it.")
        if (!creating || joining.length === 0)
            return ""
        const names = joining.slice(0, 2).map(i => i.name)
        if (joining.length === 1)
            return qsTr("%1 will be added.").arg(names[0])
        if (joining.length === 2)
            return Format.fill(qsTr("%1 and %2 will be added."), names[0], names[1])
        return Format.fill(qsTr("%1, %2 and %3 more will be added."), names[0], names[1], joining.length - 2)
    }
    width: Math.min(440, roomWide - 48)

    function edit(group) {
        creating = false
        choosing = false
        joining = []
        original = group.name
        icon = group.icon
        color = group.color
        nameField.text = group.name
        open()
    }

    function create() {
        creating = true
        choosing = joining.length === 0
        chosen = []
        instanceSearch.text = ""
        original = ""
        icon = "folder"
        color = ""
        nameField.text = ""
        open()
    }

    readonly property string cleanName: nameField.text.trim()
    readonly property bool taken: cleanName !== original && Library.groups.some(g => g.name !== original && g.name.toLowerCase() === cleanName.toLowerCase())
    readonly property bool valid: cleanName.length > 0 && !taken && (!choosing || chosen.length > 0)

    function submit() {
        if (!valid)
            return
        if (choosing)
            joining = chosen.map(id => Library.byId(id)).filter(i => i !== null)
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
        visible: dialog.choosing
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("Instances")
            role: "caption"
            color: Theme.textMuted
        }
        SearchField {
            id: instanceSearch
            visible: dialog.choosing && Library.count > 8
            width: parent.width
            placeholderText: qsTr("Find an instance")
            onTextChanged: dialog.filter = text
        }
        Label {
            visible: dialog.choosing && dialog.offered.length === 0
            width: parent.width
            text: qsTr("No instance matches \"%1\"").arg(dialog.filter.trim())
            color: Theme.textDim
        }
        ListView {
            id: instanceList
            objectName: "groupInstances"
            visible: count > 0
            width: parent.width
            height: Math.min(count, 5) * 38
            clip: true
            model: dialog.offered
            interactive: count > 5
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Instances")

            Keys.onSpacePressed: dialog.toggle(dialog.offered[currentIndex])
            Keys.onReturnPressed: dialog.toggle(dialog.offered[currentIndex])
            Keys.onEnterPressed: dialog.toggle(dialog.offered[currentIndex])

            SmoothWheel {
                flickable: instanceList
                enabled: instanceList.interactive
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: entry

                required property var modelData
                required property int index
                readonly property bool ticked: dialog.chosen.indexOf(modelData.instanceId) >= 0

                width: instanceList.width
                height: 38

                Accessible.role: Accessible.CheckBox
                Accessible.name: modelData.name
                Accessible.checkable: true
                Accessible.checked: ticked
                Accessible.onPressAction: dialog.toggle(entry.modelData)
                Accessible.onToggleAction: dialog.toggle(entry.modelData)

                HoverHandler {
                    id: entryHover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    gesturePolicy: TapHandler.ReleaseWithinBounds
                    onTapped: {
                        instanceList.currentIndex = entry.index
                        dialog.toggle(entry.modelData)
                    }
                }
                FocusRing {
                    visible: entry.ListView.isCurrentItem && instanceList.activeFocus
                    anchors.margins: 1
                    ringRadius: Theme.radiusSm
                    z: 3
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radiusSm
                    color: entryHover.hovered ? Theme.raised : "transparent"
                }
                CheckBox {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    checked: entry.ticked
                    focusPolicy: Qt.NoFocus
                    Accessible.ignored: true
                    onClicked: {
                        dialog.toggle(entry.modelData)
                        checked = Qt.binding(() => entry.ticked)
                    }
                }
                PackIcon {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24
                    source: entry.modelData.icon
                }
                Label {
                    x: 70
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 14
                    text: entry.modelData.name
                    color: entry.ticked ? Theme.text : Theme.textMuted
                }
            }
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
