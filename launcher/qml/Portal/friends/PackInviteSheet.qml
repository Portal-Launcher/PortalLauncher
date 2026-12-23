import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// One invite to a pack, opened from its line in the bell or on Home: who sent it, what is in it, and what saying yes
// does. It installs something, so it is looked at before it is answered.
Dialog {
    id: sheet
    objectName: "packInviteSheet"

    // The key of its notice: "together.<id>" came through Portal, "invite.<id>" through Modrinth.
    property string key: ""
    readonly property bool byPortal: key.startsWith("together.")
    readonly property string about: key.slice(key.indexOf(".") + 1)
    readonly property var sent: byPortal && Together.signedIn ? Together.invites.find(v => v.id === about) || null : null
    readonly property var invite: {
        // Looked up again whenever the list changes: an invite can be taken back while it is read.
        const all = Friends.invites
        return !byPortal && all.length > 0 && about.length > 0 ? Friends.inviteById(about) : null
    }
    readonly property bool gone: sent === null && invite === null
    onGoneChanged: if (gone) close()

    readonly property string phase: invite ? invite.state : "pending"
    readonly property string from: sent ? sent.name : invite ? String(invite.from || "") : ""
    readonly property string pack: sent ? (sent.game && sent.game.name ? sent.game.name : qsTr("A pack they share")) : invite ? invite.pack : ""
    readonly property var instance: Library.revision >= 0 && invite && invite.instanceId.length > 0 ? Library.byId(invite.instanceId) : null
    // An invite can arrive before the pack has been read, so only what is known is said.
    readonly property string facts: {
        const known = []
        const game = sent ? sent.game || {} : {}
        const minecraft = sent ? game.minecraft || "" : invite ? invite.mcVersion : ""
        const loader = sent ? game.loaderName || "" : invite ? invite.loader : ""
        if (String(minecraft).length > 0)
            known.push(qsTr("Minecraft %1").arg(minecraft))
        if (String(loader).length > 0)
            known.push(loader)
        if (invite && invite.modCount > 0)
            known.push(qsTr("%Ln mods", "", invite.modCount))
        if (invite && invite.sizeBytes > 0)
            known.push(Social.bytes(invite.sizeBytes))
        return known.join(", ")
    }

    function show(noticeKey) {
        key = noticeKey
        if (gone) {
            App.toast("info", qsTr("That invite has run out"), "")
            return
        }
        open()
    }

    title: phase === "installed" ? qsTr("%1 is ready").arg(pack) : from.length > 0 ? qsTr("%1 invites you to a pack").arg(from) : qsTr("You are invited to a pack")

    Column {
        width: parent ? parent.width : 0
        spacing: 6

        Label {
            width: parent.width
            text: sheet.pack
            role: "title"
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
        Label {
            visible: text.length > 0
            width: parent.width
            text: sheet.facts
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Item { width: 1; height: 6 }
        Label {
            width: parent.width
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
            color: sheet.phase === "failed" ? Theme.danger : Theme.textMuted
            text: sheet.phase === "installed" ? qsTr("It is in your library now.")
                : sheet.phase === "installing" ? sheet.invite.stage
                : sheet.phase === "failed" ? (sheet.invite.error.length > 0 ? sheet.invite.error : qsTr("The install stopped before it finished."))
                : sheet.byPortal && !Friends.packsSignedIn ? qsTr("Shared packs come through Modrinth, so getting it asks you to sign in there. It is added to your library as a new instance.")
                : qsTr("It is added to your library as a new instance and follows the pack's updates. Your other instances stay as they are.")
        }
        ProgressBar {
            visible: sheet.phase === "installing"
            width: parent.width
            height: 6
            value: sheet.invite ? sheet.invite.progress : 0
        }
    }

    actions: [
        Button {
            objectName: "packInviteNo"
            visible: sheet.phase === "pending" || sheet.phase === "failed"
            text: qsTr("Not now")
            onClicked: {
                // It can be taken back for a moment, like in the list.
                const key = sheet.key
                sheet.close()
                if (sheet.phase === "pending")
                    Notices.refuse(key)
            }
        },
        Button {
            objectName: "packInviteYes"
            visible: sheet.phase === "pending" || sheet.phase === "failed"
            variant: "primary"
            iconName: "download"
            text: sheet.phase === "failed" ? qsTr("Try again") : qsTr("Get the pack")
            onClicked: {
                if (sheet.byPortal) {
                    // The Friends page opens and shows it arrive.
                    const id = sheet.about
                    sheet.close()
                    Together.acceptInvite(id)
                } else {
                    Friends.acceptInvite(sheet.invite)
                }
            }
        },
        Button {
            visible: sheet.phase === "installing" || sheet.phase === "installed"
            text: qsTr("Close")
            onClicked: sheet.close()
        },
        Button {
            objectName: "packInvitePlay"
            visible: sheet.phase === "installed"
            variant: "primary"
            iconName: "play"
            text: qsTr("Play")
            enabled: sheet.instance !== null && !sheet.instance.running && !sheet.instance.launching
            onClicked: {
                const made = sheet.instance
                sheet.close()
                Library.launch(made)
            }
        }
    ]
}
