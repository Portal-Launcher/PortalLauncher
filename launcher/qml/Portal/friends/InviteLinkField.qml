import QtQuick
import Portal
import Portal.Backend

// The way in for an invite that came over chat: paste the link a friend sent
// (a modrinth.com/share link, a portal:// link or the bare code) and it lands
// with the other invites, where it can be accepted. One line under the field
// says what came of it.
Item {
    id: field

    // What the last lookup came to: "", "good", "info", "bad".
    property string tone: ""
    property string message: ""
    property string waitingFor: ""
    // The instance of a pack the link was for, when it is already yours.
    property string ownedInstance: ""

    signal openRequested(string instanceId)
    // A link was found and its invite is now on the page.
    signal found(string packId)

    // The pack a found link was for. The line about it goes once its invite is answered.
    property string foundPack: ""

    readonly property string typed: input.text.trim()
    readonly property bool readable: typed.length > 0 && Friends.inviteIdFrom(typed).length > 0
    readonly property var foundInvite: foundPack.length > 0 && Friends.invites.length >= 0 ? Friends.inviteById(foundPack) : null
    readonly property bool foundAnswered: foundPack.length > 0 && (foundInvite === null || foundInvite.state !== "pending")

    implicitHeight: column.implicitHeight

    // Later, not inside the change itself: clearing foundPack is what this depends on.
    onFoundAnsweredChanged: if (foundAnswered) Qt.callLater(field.reset)

    function focusField() {
        input.forceActiveFocus()
        input.selectAll()
    }

    function reset() {
        tone = ""
        message = ""
        ownedInstance = ""
        foundPack = ""
    }

    function submit() {
        if (!readable || waitingFor.length > 0)
            return
        reset()
        // Without Modrinth it waits for the sign-in, and the message says so; nothing comes back to wait for here.
        if (!Friends.packsSignedIn) {
            Friends.openInviteText(typed)
            return
        }
        waitingFor = Friends.inviteIdFrom(typed)
        Friends.openInviteText(typed)
    }

    Connections {
        target: Friends
        // Another account, or none, makes whatever the line said beside the point.
        function onSessionChanged() {
            field.waitingFor = ""
            field.reset()
        }
        function onInviteLooked(linkId, outcome, packId, name) {
            if (linkId !== field.waitingFor)
                return
            field.waitingFor = ""
            switch (outcome) {
            case "found":
                field.tone = "good"
                field.message = qsTr("Found %1. It waits at the top with your invites.").arg(name)
                input.clear()
                // A turn later, once the invite surely sits in the list.
                Qt.callLater(() => field.foundPack = packId)
                field.found(packId)
                break
            case "already": {
                const pack = Sharing.byId(packId)
                field.tone = "info"
                field.message = qsTr("You already have %1.").arg(pack ? pack.name : name)
                field.ownedInstance = pack ? pack.instanceId : ""
                input.clear()
                break
            }
            case "gone":
                field.tone = "bad"
                field.message = qsTr("That invite expired or was already used. Ask for a new link.")
                break
            default:
                field.tone = "bad"
                field.message = qsTr("Could not reach Modrinth. Try again in a moment.")
            }
        }
    }

    Column {
        id: column
        width: parent.width
        spacing: 8

        Row {
            width: parent.width
            spacing: 8

            TextField {
                id: input
                objectName: "inviteLinkField"
                width: parent.width - open.width - 8
                iconName: "link"
                placeholderText: qsTr("Paste an invite link")
                invalid: (field.typed.length > 0 && !field.readable) || field.tone === "bad"
                onTextEdited: {
                    field.tone = ""
                    field.message = ""
                    field.ownedInstance = ""
                }
                onAccepted: field.submit()

                Accessible.name: qsTr("Invite link")
            }
            Button {
                id: open
                objectName: "inviteLinkOpen"
                variant: "secondary"
                text: qsTr("Open")
                busy: field.waitingFor.length > 0
                enabled: field.readable
                onClicked: field.submit()
            }
        }

        Row {
            id: note
            readonly property string text: field.typed.length > 0 && !field.readable && field.message.length === 0
                                            ? qsTr("That is not an invite link. They look like modrinth.com/share/ and a code.") : field.message
            readonly property string mood: field.typed.length > 0 && !field.readable && field.message.length === 0 ? "bad" : field.tone
            readonly property color ink: mood === "bad" ? Theme.danger : mood === "good" ? Theme.positive : Theme.textMuted

            visible: text.length > 0
            width: parent.width
            spacing: 8

            Icon {
                y: 1
                name: note.mood === "bad" ? "circle-alert" : note.mood === "good" ? "check" : "info"
                size: 15
                color: note.ink
            }
            Label {
                width: parent.width - 23 - (openOwned.visible ? openOwned.width + 8 : 0)
                text: note.text
                role: "small"
                color: note.mood === "info" ? Theme.textMuted : note.ink
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25

                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            Button {
                id: openOwned
                visible: field.ownedInstance.length > 0
                size: "sm"
                text: qsTr("Open it")
                onClicked: field.openRequested(field.ownedInstance)
            }
        }
    }
}
