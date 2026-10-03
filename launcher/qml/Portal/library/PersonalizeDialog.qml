import QtQuick
import Portal
import Portal.Backend

// Name, icon, cover and group for one instance. Changes show on the preview
// card as you make them; Cancel puts everything back.
Dialog {
    id: dialog

    property var instance: null
    property var before: ({})

    title: qsTr("Make it yours")
    width: Math.min(720, parent.width - 48)

    function show(target) {
        instance = target
        before = { name: target.name, icon: target.icon, cover: target.cover, group: target.group }
        nameField.text = target.name
        const groups = Library.groups.filter(g => g.name.length > 0)
        groupSelect.currentIndex = Math.max(0, groups.findIndex(g => g.name === target.group) + 1)
        open()
    }

    function revert() {
        if (!instance)
            return
        Library.rename(instance, before.name)
        Library.setIcon(instance, before.icon)
        Library.setCover(instance, before.cover)
        Library.setGroup(instance, before.group)
    }

    onOpened: nameField.forceActiveFocus()

    Row {
        width: parent.width
        spacing: 20

        Column {
            width: 232
            spacing: 10

            InstanceCard {
                width: parent.width
                instance: dialog.instance
                enabled: false
            }
            Label {
                width: parent.width
                text: qsTr("This is how it looks in your library.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }

        Column {
            width: parent.width - 252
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
                    id: nameField
                    objectName: "personalizeName"
                    width: parent.width
                    onTextEdited: if (text.trim().length > 0) Library.rename(dialog.instance, text.trim())
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Row {
                    width: parent.width
                    Label {
                        width: parent.width - chooseIcon.width
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Icon")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Button {
                        id: chooseIcon
                        size: "sm"
                        variant: "ghost"
                        iconName: "upload"
                        text: qsTr("Use an image")
                        onClicked: App.openLegacy("pickIcon", dialog.instance.instanceId)
                    }
                }
                TilePicker {
                    width: parent.width
                    items: Catalog.icons
                    current: dialog.instance ? dialog.instance.icon : ""
                    onPicked: url => Library.setIcon(dialog.instance, url)
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Row {
                    width: parent.width
                    Label {
                        width: parent.width - coverButtons.width
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Cover")
                        role: "caption"
                        color: Theme.textMuted
                    }
                    Row {
                        id: coverButtons
                        spacing: 4
                        Button {
                            size: "sm"
                            variant: "ghost"
                            iconName: "camera"
                            text: qsTr("From a screenshot")
                            onClicked: App.openLegacy("pickScreenshot", dialog.instance.instanceId)
                        }
                        Button {
                            size: "sm"
                            variant: "ghost"
                            iconName: "upload"
                            text: qsTr("Use an image")
                            onClicked: App.openLegacy("pickCover", dialog.instance.instanceId)
                        }
                    }
                }
                TilePicker {
                    width: parent.width
                    wide: true
                    pixelated: true
                    items: Catalog.covers
                    current: dialog.instance ? dialog.instance.cover : ""
                    onPicked: url => Library.setCover(dialog.instance, url)
                }
            }

            Column {
                width: parent.width
                spacing: 6

                Label {
                    text: qsTr("Group")
                    role: "caption"
                    color: Theme.textMuted
                }
                Select {
                    id: groupSelect
                    width: 220
                    model: [qsTr("No group")].concat(Library.groups.filter(g => g.name.length > 0).map(g => g.title))
                    onActivated: index => {
                        const groups = Library.groups.filter(g => g.name.length > 0)
                        Library.setGroup(dialog.instance, index > 0 ? groups[index - 1].name : "")
                    }
                }
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: {
                dialog.revert()
                dialog.close()
            }
        },
        Button {
            objectName: "personalizeDone"
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
