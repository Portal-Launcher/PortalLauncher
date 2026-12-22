import QtQuick
import Portal
import Portal.Backend

// Which of your instances goes into a friend's world. Portal only asks when it
// cannot tell by itself: the game version is the same in all that are listed,
// and the ones that also have the same loader or the same pack come first.
Dialog {
    id: dialog

    property string userId: ""
    property string friendName: ""
    property var game: ({})
    property string inviteId: ""
    property var options: []

    // The New instance window, with the friend's game version and loader already chosen.
    signal createRequested(var preset)
    // The friend's pack is being fetched; whoever hears this asks again once it is there.
    signal packRequested(var wait)

    readonly property string wanted: {
        const parts = []
        if (game.minecraft)
            parts.push(qsTr("Minecraft %1").arg(game.minecraft))
        if (game.loaderName)
            parts.push(game.loaderName)
        return parts.join(" · ")
    }
    readonly property bool hasPack: String(game.pack || "").length > 0
    // The friend's world is open and waits for the answer: turning this down is turning back.
    readonly property bool waiting: Together.visit.step === "matching" && Together.visit.host === userId
    onWaitingChanged: if (!waiting && opened && inviteId.length === 0) close()
    onClosed: if (waiting) Together.leave()

    function ask(userId, name, game, inviteId) {
        dialog.userId = userId
        dialog.friendName = name
        dialog.game = game || ({})
        dialog.inviteId = inviteId || ""
        dialog.options = Together.choices(dialog.game)
        open()
    }

    function choose(instanceId) {
        // An invite that ran out while the pack was coming is no way in any more; asking to join is.
        if (dialog.inviteId.length > 0 && Together.invites.some(one => one.id === dialog.inviteId))
            Together.acceptInvite(dialog.inviteId, instanceId)
        else
            Together.joinWith(dialog.userId, instanceId)
        close()
    }

    function fitWords(option) {
        if (option.fit === "pack")
            return qsTr("The same pack")
        if (option.fit === "loader")
            return dialog.game.loaderName ? qsTr("Same version and %1").arg(dialog.game.loaderName) : qsTr("Same version, no mod loader")
        return qsTr("Same version, %1. Mods may not match.").arg(option.loader && option.loader.length > 0 ? option.loader : qsTr("another loader"))
    }

    objectName: "chooseInstanceDialog"
    title: options.length > 0 ? qsTr("Which instance joins %1?").arg(friendName) : qsTr("Nothing here can join %1 yet").arg(friendName)
    subtitle: options.length > 0
        ? qsTr("%1 is playing %2. The game has to be the same on both sides, mods included.").arg(friendName).arg(game.name && game.name.length > 0 ? (wanted.length > 0 ? qsTr("%1 (%2)").arg(game.name).arg(wanted) : game.name) : wanted.length > 0 ? wanted : qsTr("Minecraft"))
        : hasPack ? qsTr("%1 is playing %2 on %3. Portal can get you the same version of it, and asks again as soon as it is ready.").arg(friendName).arg(game.name || qsTr("a pack")).arg(wanted)
                  : qsTr("%1 is playing on %2, and none of your instances has that game version. Make one with the same version and loader. Portal asks again as soon as it is ready.").arg(friendName).arg(wanted)

    Column {
        // With nothing to choose it takes no room, so no empty band sits above the buttons.
        visible: dialog.options.length > 0
        width: parent ? parent.width : 0
        spacing: 4

        Repeater {
            model: dialog.options

            Rectangle {
                id: option
                required property var modelData
                required property int index

                width: parent.width
                height: Math.max(56, optionWords.height + 20)
                radius: Theme.radius
                color: hover.hovered || Pad.within(option) ? Theme.raised : "transparent"

                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                // The whole row chooses, not only its button.
                TapHandler {
                    onTapped: dialog.choose(option.modelData.instanceId)
                }

                Rectangle {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 36
                    height: 36
                    radius: 8
                    color: Theme.sunken

                    // The instance's own picture, drawn the way the library draws it.
                    InstanceArt {
                        anchors.fill: parent
                        radius: 8
                        instance: Library.byId(option.modelData.instanceId)
                        decodeSize: Qt.size(72, 72)
                    }
                }
                Column {
                    id: optionWords
                    x: 58
                    width: parent.width - 58 - pick.width - 22
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: option.modelData.name
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: dialog.fitWords(option.modelData)
                        role: "small"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        color: option.modelData.fit === "version" ? Theme.warning : Theme.textMuted
                    }
                }
                Button {
                    id: pick
                    objectName: "chooseInstance-" + option.index
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    variant: option.index === 0 && option.modelData.fit !== "version" ? "primary" : "secondary"
                    iconName: "play"
                    text: qsTr("Join")
                    focus: option.index === 0
                    Accessible.name: qsTr("Join with %1").arg(option.modelData.name)
                    onClicked: dialog.choose(option.modelData.instanceId)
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
            objectName: "chooseGetPack"
            visible: dialog.hasPack
            variant: dialog.options.length === 0 ? "primary" : "secondary"
            iconName: "download"
            text: qsTr("Get the pack")
            onClicked: {
                if (!Together.openPack(dialog.game))
                    return
                dialog.packRequested({ userId: dialog.userId, friendName: dialog.friendName, game: dialog.game, inviteId: dialog.inviteId, pack: true })
                dialog.close()
            }
        },
        Button {
            objectName: "chooseCreate"
            visible: !dialog.hasPack && dialog.options.length === 0
            variant: "primary"
            iconName: "plus"
            text: qsTr("Make an instance")
            onClicked: {
                dialog.close()
                dialog.createRequested({ from: "game", minecraft: dialog.game.minecraft || "", loader: dialog.game.loaderName || dialog.game.loader || "",
                                         userId: dialog.userId, friendName: dialog.friendName, game: dialog.game, inviteId: dialog.inviteId })
            }
        }
    ]
}
