import QtQuick
import Portal
import Portal.Backend

// The friends and sharing surfaces that can appear over any page: the share
// dialog, the member update dialog, and the notices you can act on. The
// shell mounts one of these; pages reach it through ShareFlow.
Item {
    id: overlay

    signal navigate(string page, var args)
    // The New instance window, from nothing ({}) or with a pack file already chosen ({ from: "file", file }).
    signal createRequested(var preset)

    Connections {
        target: ShareFlow
        function onShareRequested(instance, view) {
            if (!Friends.packsSignedIn) {
                App.toast("info", qsTr("Sign in with Modrinth to share"), Friends.source === "portal"
                          ? qsTr("A shared pack is kept on Modrinth, so sharing needs a Modrinth account. Connect one on the Friends page.")
                          : qsTr("Sharing uses your Modrinth account. Sign in on the Friends page."))
                overlay.navigate("friends", {})
                return
            }
            // A pack you joined is not yours to manage; it has the update window.
            const joined = instance ? Sharing.packFor(instance) : null
            if (joined && joined.role === "member")
                updateDialog.show(joined)
            else
                shareDialog.show(instance, view)
        }
        function onUpdateRequested(pack) {
            updateDialog.show(pack)
        }
    }

    // Said once to somebody who has a Minecraft account here and has never had the Portal account on: that it
    // exists, and that it is off until they say so. Never during first-run setup.
    Timer {
        interval: 8000
        running: Together.unmentioned && !Together.signedIn && !Setup.needed
        onTriggered: {
            Together.mentioned()
            App.toastAction("info", qsTr("Friends, without a second account"),
                            qsTr("Portal can show your Minecraft friends and let you play in each other's worlds. It is off, and nothing is sent, until you switch it on."),
                            qsTr("Take a look"), "together.look")
        }
    }
    // Signed in for the first time, on by itself with the Minecraft account: said once, with the way out.
    Timer {
        interval: 4000
        running: Together.untold && !Setup.needed
        onTriggered: {
            Together.mentioned()
            App.toastAction("info", qsTr("You're on Portal as %1").arg(Together.name),
                            qsTr("Your Portal account is your Minecraft account. Friends add you by your Minecraft name, and you add them by theirs. Settings, Portal account, switches it off."),
                            qsTr("Find friends"), "together.look")
        }
    }
    // Somebody who said yes before the question named any hardware: told once that it does now, and where to answer.
    // Nothing named is sent until they do.
    Timer {
        interval: 6000
        running: Together.namesUntold && !Together.untold && !Setup.needed
        onTriggered: {
            Together.namesTold()
            App.toastAction("info", qsTr("May Portal know your graphics card?"),
                            qsTr("You help make Portal better. It can now also send the names of your processor and graphics card. It does not until you switch that on."),
                            qsTr("See the switch"), "together.names")
        }
    }
    Connections {
        target: App
        function onToastActionTriggered(key) {
            if (key === "together.names")
                overlay.navigate("settings", { section: "portal" })
            if (key !== "together.look")
                return
            // Somebody whose friends come from Modrinth sees those on the Friends page; the switch and what it means are in Settings.
            if (Friends.signedIn && Friends.source !== "portal")
                overlay.navigate("settings", { section: "portal" })
            else
                overlay.navigate("friends", {})
        }
    }

    // A link the launcher was started with, or handed by a second launcher process.
    function openLink(kind, id) {
        switch (kind) {
        case "pack":
            overlay.navigate("friends", {})
            Friends.openInvite(id)
            break
        case "friend":
            if (!Friends.signedIn)
                App.toast("info", Together.available ? qsTr("Sign in to add %1").arg(id) : qsTr("Sign in with Modrinth to add %1").arg(id),
                          qsTr("The request is ready as soon as you are signed in."))
            ShareFlow.pendingFriend = id
            overlay.navigate("friends", {})
            break
        case "instance":
            if (Library.byId(id))
                overlay.navigate("instance", { id: id })
            else
                App.toast("warning", qsTr("That instance is not in your library"), id)
            break
        default:
            App.toast("info", qsTr("Portal cannot add a single mod from a link yet"), qsTr("Open an instance and add it from its Content tab."))
        }
    }

    function drainLinks() {
        for (const link of Friends.takeLinks())
            openLink(link.kind, link.id)
    }

    Component.onCompleted: Qt.callLater(overlay.drainLinks)

    Connections {
        target: Friends
        function onLinkReceived(kind, id) {
            Qt.callLater(overlay.drainLinks)
        }
        // A friend link that waited for the sign-in.
        function onSessionChanged() {
            if (Friends.signedIn && ShareFlow.pendingFriend.length > 0)
                overlay.navigate("friends", {})
        }
    }

    Connections {
        target: Sharing
        function onMemberJoined(pack, name) {
            App.toast("success", qsTr("%1 joined %2").arg(name).arg(pack.name), "")
        }
    }

    ShareDialog {
        id: shareDialog
        onNavigate: (page, args) => overlay.navigate(page, args)
    }

    PackUpdateDialog {
        id: updateDialog
        onNavigate: (page, args) => overlay.navigate(page, args)
    }

    SocialToasts {
        id: notices
        anchors.right: parent.right
        anchors.rightMargin: 20
        y: 64
        quiet: ShareFlow.friendsVisible
        onOpenRequested: id => overlay.navigate("instance", { id: id })
    }

    // Playing in each other's worlds: what wants an answer shows over any page but Friends, which has it in place.
    // In a narrow window the cards sit at the bottom corner, where no page keeps its title.
    TogetherPanel {
        id: together
        objectName: "togetherNotices"
        readonly property bool low: overlay.width < 1100
        visible: Together.signedIn && together.any && !ShareFlow.friendsVisible
        anchors.right: parent.right
        anchors.rightMargin: 20
        y: low ? overlay.height - height - 20 : notices.y + notices.height + (notices.height > 0 ? 8 : 0)
        width: low ? 340 : 372
        showWorld: false
        floating: true
    }

    ChooseInstanceDialog {
        id: chooser
        onCreateRequested: preset => {
            // Once the instance is there, the question of which one joins comes back by itself.
            overlay.pendingJoin = preset
            pendingFor.restart()
            overlay.createRequested(preset)
        }
    }

    property var pendingJoin: null
    Timer {
        id: pendingFor
        interval: 15 * 60 * 1000
        onTriggered: overlay.pendingJoin = null
    }
    Connections {
        target: Library
        enabled: overlay.pendingJoin !== null
        function onChanged() {
            const wait = overlay.pendingJoin
            if (!wait || Together.choices(wait.game).length === 0)
                return
            overlay.pendingJoin = null
            chooser.ask(wait.userId, wait.friendName, wait.game, wait.inviteId)
        }
    }

    Connections {
        target: Together
        function onChooseInstance(userId, name, game, inviteId) {
            chooser.ask(userId, name, game, inviteId)
        }
        // A pack invite that came through Portal ends in the same place as a pasted link.
        function onPackInviteAccepted(link) {
            Friends.takeInvite(link)
            overlay.navigate("friends", {})
        }
        // One of your own packs, fetched from the account: the New instance window takes it from here.
        function onPackFetched(file, name) {
            overlay.createRequested({ from: "file", file: file })
        }
        function onTellDirect() {
            directNote.open()
        }
        function onWelcomed() {
            // one note for a new account: this one, not the later "You're on Portal" too
            Together.mentioned()
            App.toast("success", qsTr("You are on Portal as %1").arg(Together.name),
                      qsTr("Friends add you by your Minecraft name. Your play statistics are kept too, and Portal's admin can see them. What friends see, and whether statistics are kept, is yours to choose in Settings, under Portal account."))
        }
    }


    // Said once, before the first time two PCs are connected: what that means, and that it is their choice.
    Dialog {
        id: directNote
        objectName: "directLineDialog"
        title: qsTr("Playing together connects your two PCs")
        subtitle: qsTr("When you play in a friend's world, or a friend plays in yours, the game goes straight from one PC to the other. It is encrypted and does not pass through Portal.")

        Label {
            width: parent ? parent.width : 0
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            color: Theme.textMuted
            // Set like the paragraph above it: one text, two paragraphs.
            lineHeight: 1.3
            text: qsTr("On a direct connection each of you can see the other's internet address, the way it is on any game server you join. Play this way with people you know. Nobody gets into a world unless its owner lets them in, and Minecraft still checks that they own the game.")
        }

        actions: [
            Button {
                text: qsTr("Not now")
                onClicked: directNote.close()
            },
            Button {
                objectName: "directLineContinue"
                variant: "primary"
                text: qsTr("Continue")
                onClicked: {
                    directNote.close()
                    Together.directUnderstood()
                }
            }
        ]
    }

    // Hooks for scripted runs of the lab host. The launcher never calls this.
    function lab(c) {
        switch (c.cmd) {
        case "friends":
            Friends.lab(c)
            break
        case "sharing": Sharing.lab(c); break
        case "share": {
            const inst = c.id ? Library.byId(c.id) : c.index !== undefined ? Library.all[c.index] : null
            if (c.close)
                shareDialog.close()
            else
                ShareFlow.share(inst, c.view || "")
            break
        }
        case "packUpdate":
            if (c.close)
                updateDialog.close()
            else if (c.focusList)
                updateDialog.focusList()
            else
                ShareFlow.showUpdate(Sharing.byId(c.pack))
            break
        }
    }
}
