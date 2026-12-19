import QtQuick
import Portal
import Portal.Backend

// Picks the instances that switch to an outfit when they launch.
Dialog {
    id: dialog

    property var outfit: null
    property var chosen: ({})   // instanceId -> true

    readonly property var shown: {
        const words = search.text.trim().toLowerCase()
        if (words.length === 0)
            return Library.all
        return Library.all.filter(i => i.name.toLowerCase().indexOf(words) >= 0)
    }
    readonly property int chosenCount: Object.keys(chosen).filter(k => chosen[k]).length

    title: outfit ? qsTr("Wear %1 at launch").arg(outfit.name) : ""
    subtitle: qsTr("Press Play on one of these instances and Portal puts this outfit on first. It stays on afterwards.")

    function show(o) {
        if (!o)
            return
        outfit = o
        const next = {}
        for (const id of o.instanceIds)
            next[id] = true
        chosen = next
        search.clear()
        open()
    }

    function toggle(instanceId) {
        const next = Object.assign({}, chosen)
        next[instanceId] = !next[instanceId]
        chosen = next
    }

    function confirm() {
        const ids = Object.keys(chosen).filter(k => chosen[k])
        const before = outfit.instanceIds.length
        Wardrobe.assignOutfit(outfit.outfitId, ids)
        if (ids.length > 0) {
            const first = Library.byId(ids[0])
            const where = ids.length === 1 && first ? first.name : qsTr("%1 instances").arg(ids.length)
            App.toast("success", qsTr("%1 goes on with %2").arg(outfit.name).arg(where),
                      qsTr("Press Play there and Portal puts it on your account first."))
        } else if (before > 0) {
            App.toast("info", qsTr("%1 is no longer tied to an instance").arg(outfit.name), "")
        }
        close()
    }

    actions: [
        Label {
            anchors.verticalCenter: parent.verticalCenter
            rightPadding: 8
            text: dialog.chosenCount === 0 ? qsTr("No instance chosen") : dialog.chosenCount === 1 ? qsTr("1 instance") : qsTr("%1 instances").arg(dialog.chosenCount)
            role: "small"
            color: Theme.textDim
        },
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "launchDialogSave"
            variant: "primary"
            text: qsTr("Save")
            onClicked: dialog.confirm()
        }
    ]

    SearchField {
        id: search
        width: parent.width
        visible: Library.all.length > 6
        placeholderText: qsTr("Filter instances")
    }

    Rectangle {
        width: parent.width
        height: Math.max(88, Math.min(6, Math.max(1, dialog.shown.length)) * 40 + 8)
        radius: Theme.radiusLg
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            model: dialog.shown
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            // The tick boxes take the keyboard; the arrows go from one to the next, not to the list.
            keyNavigationEnabled: false

            SmoothWheel {
                flickable: list
            }

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData
                readonly property var other: {
                    const o = Wardrobe.outfitForInstance(modelData.instanceId)
                    return o && dialog.outfit && o.outfitId !== dialog.outfit.outfitId ? o : null
                }

                width: list.width
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.rightMargin: 10
                    radius: Theme.radiusSm
                    color: hover.hovered || Pad.within(row) ? Theme.hover : "transparent"
                }
                HoverHandler {
                    id: hover
                }
                CheckBox {
                    x: 10
                    width: parent.width - 30 - note.width
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData.name
                    checked: dialog.chosen[row.modelData.instanceId] === true
                    onToggled: {
                        dialog.toggle(row.modelData.instanceId)
                        // The click cut the binding; tie it back so the next outfit shows its own choices.
                        checked = Qt.binding(() => dialog.chosen[row.modelData.instanceId] === true)
                    }
                }
                Label {
                    id: note
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.other ? qsTr("Now %1").arg(row.other.name) : row.modelData.mcVersion
                    role: "meta"
                    color: row.other ? Theme.accentText : Theme.textDim
                }
            }
        }

        Label {
            anchors.centerIn: parent
            width: parent.width - 40
            visible: dialog.shown.length === 0
            horizontalAlignment: Text.AlignHCenter
            text: Library.all.length === 0 ? qsTr("You have no instances yet. Create one in the Library first.") : qsTr("No instance matches that.")
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }
}
