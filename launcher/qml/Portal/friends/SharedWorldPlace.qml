import QtQuick
import Portal
import Portal.Backend

// In which instance a shared world is played on this PC. Those that fit come first; one can be made for it.
Dialog {
    id: dialog

    property string worldId: ""
    property var world: ({})
    property var options: []

    function ask(id, options) {
        worldId = id
        world = SharedWorlds.world(id)
        dialog.options = options
        open()
    }
    function choose(instanceId) {
        SharedWorlds.setPlace(worldId, instanceId)
        close()
    }

    readonly property string game: {
        const g = world.game || {}
        const parts = []
        if (g.minecraft)
            parts.push(qsTr("Minecraft %1").arg(g.minecraft))
        if (g.loaderName)
            parts.push(g.loaderName)
        return parts.join(", ")
    }

    objectName: "sharedWorldPlace"
    title: qsTr("Choose an instance for %1").arg(world.name || "")
    subtitle: options.length > 0 ? qsTr("It runs %1. The world is added to the instance you choose. If the mods don't match, Portal sets up a separate instance with the right ones.").arg(game)
                                 : qsTr("It runs %1, and none of your instances has that version. Portal can make one for it.").arg(game)

    Column {
        visible: dialog.options.length > 0
        width: parent ? parent.width : 0
        spacing: 4

        Repeater {
            model: dialog.options.slice(0, 5)

            Rectangle {
                id: option
                required property var modelData
                required property int index

                width: parent.width
                height: 70
                radius: Theme.radius
                color: hover.hovered || Pad.within(option) ? Theme.raised : "transparent"

                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: dialog.choose(option.modelData.instanceId)
                }
                InstanceArt {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 88
                    height: 50
                    radius: Theme.radius
                    instance: Library.byId(option.modelData.instanceId)
                    decodeSize: Qt.size(192, 108)
                }
                Column {
                    x: 112
                    width: parent.width - 112 - pick.width - 22
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: option.modelData.name
                        role: "title"
                    }
                    Label {
                        width: parent.width
                        role: "small"
                        color: option.modelData.fit === "version" ? Theme.warning : Theme.textMuted
                        text: option.modelData.fit === "pack" ? qsTr("The same pack") : option.modelData.fit === "loader" ? qsTr("Same version and mod loader") : qsTr("Same version, another mod loader")
                    }
                }
                Button {
                    id: pick
                    objectName: "sharedWorldPlace-" + option.index
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: option.index === 0 && option.modelData.fit === "pack" ? "primary" : "secondary"
                    text: qsTr("Play it here")
                    Accessible.name: qsTr("Play it in %1").arg(option.modelData.name)
                    onClicked: dialog.choose(option.modelData.instanceId)
                }
            }
        }
    }

    actions: [
        Button {
            text: qsTr("Not now")
            onClicked: dialog.close()
        },
        Button {
            objectName: "sharedWorldMakePlace"
            variant: dialog.options.length === 0 || dialog.options[0].fit !== "pack" ? "primary" : "secondary"
            iconName: "plus"
            text: qsTr("Create an instance")
            onClicked: {
                dialog.close()
                SharedWorlds.makePlace(dialog.worldId)
            }
        }
    ]
}
