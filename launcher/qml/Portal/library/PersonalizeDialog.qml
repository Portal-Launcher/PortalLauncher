import QtQuick
import Portal
import Portal.Backend

// Name, icon, cover and group for one instance. Changes show on the preview
// card as you make them; Cancel puts everything back.
Dialog {
    id: dialog

    property var instance: null
    property var before: ({})
    // Done keeps what was changed; any other way out (Cancel, Escape, the X, a click outside) puts it back.
    property bool kept: false
    readonly property bool ownCover: instance !== null && instance.coverChosen === true

    title: qsTr("Name, icon and cover")
    width: Math.min(720, roomWide - 48)

    function show(target) {
        instance = target
        kept = false
        // A picture of one's own that is too small to fill the card shows as the mark, not as `cover`.
        const cover = target.coverChosen ? (String(target.cover).length > 0 ? target.cover : target.posterMark) : ""
        before = { name: target.name, icon: target.icon, cover: cover, group: target.group }
        nameField.text = target.name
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
    onClosed: if (!kept) revert()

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
            // The group sits under the card it files, where the column had room going spare.
            Item {
                width: 1
                height: 4
            }
            Label {
                text: qsTr("Group")
                role: "caption"
                color: Theme.textMuted
            }
            Select {
                id: groupSelect
                readonly property var named: Library.groups.filter(g => g.name.length > 0)
                width: parent.width
                model: [qsTr("No group")].concat(named.map(g => g.title))
                // A new list puts a Select on its first row, so it asks again after one.
                currentIndex: {
                    const m = model
                    return Math.max(0, named.findIndex(g => g.name === (dialog.instance ? dialog.instance.group : "")) + 1)
                }
                onActivated: index => Library.setGroup(dialog.instance, index > 0 ? named[index - 1].name : "")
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
                // Which cover it has now, and the way back to the one Portal picks.
                Row {
                    width: parent.width
                    spacing: 8

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - (automatic.visible ? automatic.width + 8 : 0)
                        text: dialog.ownCover ? qsTr("Your own picture.") : qsTr("Picked for you: the pack's artwork, or your latest screenshot.")
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Button {
                        id: automatic
                        visible: dialog.ownCover
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        iconName: "rotate-ccw"
                        text: qsTr("Restore")
                        tip: qsTr("Go back to the pack's artwork, or your latest screenshot")
                        onClicked: Library.setCover(dialog.instance, "")
                    }
                }
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "personalizeDone"
            variant: "primary"
            text: qsTr("Done")
            onClicked: {
                dialog.kept = true
                dialog.close()
            }
        }
    ]
}
