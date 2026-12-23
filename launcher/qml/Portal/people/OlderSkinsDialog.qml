import QtQuick
import Portal
import Portal.Backend

// Skins of yours this PC remembers from before the profile noted them. Nothing is ticked: only what is picked here
// leaves the PC, and only as the name Mojang gave the picture.
Dialog {
    id: dialog
    objectName: "olderSkins"

    property var skins: []
    property var picked: ({})
    readonly property int count: Object.keys(picked).length

    function begin() {
        picked = ({})
        open()
    }
    function toggle(key) {
        const next = Object.assign({}, picked)
        if (next[key])
            delete next[key]
        else
            next[key] = true
        picked = next
    }

    width: Math.min(720, roomWide - 48)
    title: qsTr("Add older skins to your profile")
    subtitle: qsTr("Portal remembers these on this PC. Pick the ones you want on your profile; they go there without a date. The rest stays here.")

    Flow {
        id: tiles
        readonly property int columns: Math.max(2, Math.floor((width + 10) / 130))
        width: parent.width
        spacing: 10
        Repeater {
            model: dialog.skins.slice(0, 60)
            LookTile {
                required property var modelData
                required property int index
                objectName: "older-" + index
                width: Math.floor((tiles.width - (tiles.columns - 1) * 10) / tiles.columns)
                height: 196
                look: ({ file: modelData.file, slim: modelData.slim, title: modelData.title })
                on: dialog.picked[modelData.key] === true
                onClicked: dialog.toggle(modelData.key)
            }
        }
    }
    actions: [
        Button { text: qsTr("Cancel"); onClicked: dialog.close() },
        Button {
            objectName: "olderAdd"
            variant: "primary"
            enabled: dialog.count > 0
            text: dialog.count === 0 ? qsTr("Add to my profile") : dialog.count === 1 ? qsTr("Add 1 skin") : qsTr("Add %1 skins").arg(dialog.count)
            onClicked: {
                People.addSkins(dialog.skins.filter(s => dialog.picked[s.key]).map(s => ({ hash: s.texture, slim: s.slim })))
                dialog.close()
            }
        }
    ]
}
