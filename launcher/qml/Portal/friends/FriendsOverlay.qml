import QtQuick
import Portal
import Portal.Backend

// The friends and sharing surfaces that can appear over any page: the share
// dialog, the member update dialog, and the notices you can act on. The
// shell mounts one of these; pages reach it through ShareFlow.
Item {
    id: overlay

    property string helpSaid   // what "Help make Portal better" sends was put on the screen, or waits its turn

    signal navigate(string page, var args)
    // The New instance window, from nothing ({}) or with a pack file already chosen ({ from: "file", file }).
    signal createRequested(var preset)

    Connections {
        target: ShareFlow
        function onShareRequested(instance, view) {
            if (!Friends.packsSignedIn) {
                shareSignIn.instanceId = instance ? instance.instanceId : ""
                shareSignIn.view = view
                shareSignIn.open()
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


    // An update that was left to run in the background has something to ask.
    Connections {
        target: Sharing
        function onAsked(pack) {
            if (!updateDialog.opened || !updateDialog.asking)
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
                            qsTr("Your Portal account is your Minecraft account. Friends add you by your Minecraft name, and you add them by theirs. You can switch it off in Settings, under Account."),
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
            App.toastAction("info", qsTr("Share the names of your processor and graphics card?"),
                            qsTr("You help make Portal better. It can now also send the names of your processor and graphics card. This is off until you switch it on."),
                            qsTr("Open settings"), "together.names")
        }
    }
    // Somebody who said yes when less was sent: told once what was added, and where it can be turned off.
    Timer {
        interval: 6000
        running: Together.helpGrown && overlay.helpSaid !== Together.uuid && !Together.untold && !Setup.needed
        onTriggered: {
            overlay.helpSaid = Together.uuid
            App.toastAction("info", qsTr("You help make Portal better"),
                            qsTr("Portal now also sends frame rates, kinds of crashes, what failed and where you install from. See it all or turn it off in Settings."),
                            qsTr("Open settings"), "together.help.grown." + Together.uuid)
        }
    }
    // Somebody who never answered, or skipped setup before that step: told once that it is on. It is on from when the
    // message has been on the screen and leaves it (onToastLeft), so nothing is sent before.
    Timer {
        interval: 6000
        running: Together.helpUntold && overlay.helpSaid !== Together.uuid && !Together.untold && !Setup.needed
        onTriggered: {
            overlay.helpSaid = Together.uuid
            App.toastAction("info", qsTr("You help make Portal better"),
                            qsTr("Portal sends which features you use, how games run and the names of your processor and graphics card. You can turn it off in Settings."),
                            qsTr("Open settings"), "together.help.untold." + Together.uuid)
        }
    }
    // The message speaks to one account. Another one chosen, or a no given while it is up: it goes, and counts for nobody.
    readonly property string helpWho: Together.uuid
    onHelpWhoChanged: {
        if (helpSaid.length === 0 || helpSaid === helpWho)
            return
        helpSaid = ""
        App.withdrawToasts("together.help.")
    }
    readonly property bool helpRefused: Together.helpAnswer === "no"
    onHelpRefusedChanged: if (helpRefused) App.withdrawToasts("together.help.")
    Connections {
        target: App
        function onToastLeft(key) {
            if (!key.startsWith("together.help."))
                return
            const [kind, who] = key.slice("together.help.".length).split(".")
            if (who.length === 0 || who !== Together.uuid)
                return
            if (Together.helpUntold && kind === "untold") {
                Together.helpTold()
                Together.answerHelp(true, true) // the words name the hardware
            } else if (Together.helpAnswer.length > 0) {
                Together.helpTold() // answered in Settings while it was up: that is the answer
            } else {
                overlay.helpSaid = "" // the account cannot be read now: said again once it can
            }
        }
        function onToastActionTriggered(key) {
            if (key === "together.names" || key.startsWith("together.help."))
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

    // Sharing is the one thing here that needs a Modrinth account. It is asked for at that moment, and the share
    // goes on where it was once the browser is done.
    Dialog {
        id: shareSignIn
        objectName: "shareSignInDialog"
        property string instanceId: ""
        property string view: ""

        // Nobody is waiting for the browser any more.
        onClosed: if (Friends.signingIn && !Friends.packsSignedIn) Friends.cancelSignIn()

        title: qsTr("Sharing a pack uses Modrinth")
        subtitle: qsTr("The pack is kept on Modrinth, and your friends' launchers get it and its updates from there. You need a free Modrinth account for it, and so does everybody who joins the pack.")

        Label {
            width: parent ? parent.width : 0
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            color: Theme.textMuted
            lineHeight: 1.3
            text: Friends.signingIn ? qsTr("Finish signing in in your browser. Modrinth’s page says Modrinth App where it means Portal, so if it waits there, press its button and let the browser open Portal.")
                                    : qsTr("Your friends list and joining each other's worlds do not need it.")
        }

        Connections {
            target: Friends
            enabled: shareSignIn.opened
            function onPackSessionChanged() {
                if (!Friends.packsSignedIn)
                    return
                shareSignIn.close()
                ShareFlow.share(shareSignIn.instanceId.length > 0 ? Library.byId(shareSignIn.instanceId) : null, shareSignIn.view)
            }
        }

        actions: [
            Button {
                text: Friends.signingIn ? qsTr("Cancel") : qsTr("Not now")
                onClicked: shareSignIn.close()
            },
            ModrinthLinkButton {
                visible: Friends.signingIn
                variant: "primary"
                copyLink: () => Friends.copyModrinthLink()
            },
            Button {
                visible: !Friends.signingIn
                objectName: "shareSignInGo"
                variant: "primary"
                iconName: "log-in"
                text: qsTr("Sign in with Modrinth")
                onClicked: Friends.signIn()
            }
        ]
    }

    SharedWorldSheets {}

    Loader {
        id: helpSheet
        active: false
        sourceComponent: HelpDialog {}
    }
    Connections {
        target: ShareFlow
        function onHelpRequested(instanceId) {
            helpSheet.active = true
            helpSheet.item.askFor(instanceId, "")
        }
    }
    Connections {
        target: HelpDesk
        function onShowWanted(id) {
            helpSheet.active = true
            helpSheet.item.show(id)
        }
        function onChangesWanted(instanceId) {
            helpSheet.active = true
            helpSheet.item.showChanges(instanceId)
        }
        function onPackWanted(share) {
            const pack = Sharing.byId(share)
            if (helpSheet.item)
                helpSheet.item.close()
            if (pack)
                ShareFlow.showUpdate(pack)
        }
        function onTold(what, problem) {
            if (problem.length > 0 && !(helpSheet.item && helpSheet.item.opened))
                App.toast("error", qsTr("That didn't work"), problem)
            else if (what === "compare" && problem.length === 0)
                App.toast("success", qsTr("Asked"), qsTr("You'll be told when they share how it runs."))
            else if (what === "ask" && problem.length === 0)
                App.toast("success", qsTr("Asked"), qsTr("You'll be told when they share how it runs."))
        }
    }

    Loader {
        id: testNews
        active: false
        sourceComponent: TestNewsDialog {}
    }
    Loader {
        id: crewSheet
        active: false
        sourceComponent: PackCrewDialog {
            onNavigate: (page, args) => overlay.navigate(page, args)
        }

        function show(share, tab) {
            active = true
            item.show(share, tab)
        }
    }
    Connections {
        target: ShareFlow
        function onCrewRequested(share, tab) { crewSheet.show(share, tab) }
    }
    Connections {
        target: Crew
        function onShowWanted(share) { crewSheet.show(share, "changes") }
        function onInstanceWanted(instanceId) {
            if (crewSheet.item)
                crewSheet.item.close()
            overlay.navigate("instance", { id: instanceId })
        }
        function onNewsWanted(instanceId) {
            testNews.active = true
            testNews.item.look(instanceId)
        }
        function onTold(share, what, problem) {
            // Its own window says it, when that is open.
            if (problem.length > 0 && !(crewSheet.item && crewSheet.item.opened))
                App.toast("error", qsTr("That didn't work"), problem)
        }
    }

    PackUpdateDialog {
        id: updateDialog
        onNavigate: (page, args) => overlay.navigate(page, args)
    }

    // Messages with friends, from the first time they are asked for. Under the notices, which move aside for it.
    Loader {
        id: chat
        readonly property real taken: item ? item.taken : 0
        y: 52
        width: parent.width
        height: parent.height - y
        active: Chat.shown || item !== null
        source: active ? "../chat/ChatPanel.qml" : ""
        // The panel stands at the right of this; the rest of it is the page's.
        onLoaded: {
            item.height = Qt.binding(() => chat.height)
            item.navigate.connect((page, args) => overlay.navigate(page, args))
        }
    }

    SocialToasts {
        id: notices
        anchors.right: parent.right
        anchors.rightMargin: 20 + chat.taken
        y: 64
        // During a game no card comes up where nobody looks; the bell sums it up afterwards.
        quiet: ShareFlow.friendsVisible || Notices.holding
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
        anchors.rightMargin: 20 + chat.taken
        y: low ? overlay.height - height - 20 : notices.y + notices.height + (notices.height > 0 ? 8 : 0)
        width: low ? 340 : 372
        showWorld: false
        floating: true
    }

    // Made the first time it is needed; it opens by itself.
    Loader {
        active: JoinMods.phase.length > 0 || item !== null
        sourceComponent: JoinModsDialog {
            parent: overlay
            onPackRequested: wait => overlay.rememberJoin(wait)
        }
    }

    ChooseInstanceDialog {
        id: chooser
        onCreateRequested: preset => {
            // Once the instance is there, the question of which one joins comes back by itself.
            overlay.rememberJoin(preset)
            overlay.createRequested(preset)
        }
        onPackRequested: wait => overlay.rememberJoin(wait)
    }

    // Who you were on the way to while a pack or an instance is being got ready. It is only that: whoever hosts
    // still decides, and it is dropped with the account it was asked with and with the friendship.
    function rememberJoin(wait) {
        overlay.pendingJoin = Object.assign({ account: Together.uuid }, wait)
        pendingFor.restart()
    }

    property var pendingJoin: null
    Timer {
        id: pendingFor
        // A large pack on a slow line takes its time.
        interval: overlay.pendingJoin && overlay.pendingJoin.pack ? 90 * 60 * 1000 : 15 * 60 * 1000
        onTriggered: overlay.pendingJoin = null
    }
    Connections {
        target: Library
        enabled: overlay.pendingJoin !== null
        function onChanged() {
            const wait = overlay.pendingJoin
            const here = wait ? Together.choices(wait.game) : []
            // One of the same Minecraft version may have been there all along; it is the pack that is waited for.
            if (here.length === 0 || (wait.pack && !here.some(o => o.fit === "pack")))
                return
            overlay.pendingJoin = null
            if (wait.account !== Together.uuid || !Friends.byId(wait.userId))
                return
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
                      qsTr("Friends add you by your Minecraft name. Your play statistics are kept too, and Portal's admin can see them. What friends see, and whether statistics are kept, is yours to choose in Settings, under Account."))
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
        case "chat": Chat.lab(c); break
        case "joinMods": JoinMods.lab(c); break
        case "worlds":
            if (c.worlds)
                SharedWorlds.lab(c)
            if (c.show)
                ShareFlow.showWorld(c.show)
            if (c.act)
                ShareFlow.actOnWorld(c.id, c.act)
            if (c.make)
                ShareFlow.keepGoing(c.make, c.world)
            break
        case "help":
            HelpDesk.lab(c)
            if (c.showNewest)
                HelpDesk.showWanted(HelpDesk.letters()[0].id)
            else if (c.show)
                HelpDesk.showWanted(c.show)
            else if (c.ask)
                ShareFlow.askForHelp(c.ask)
            else if (c.changes)
                HelpDesk.showChanges(c.changes)
            break
        case "crew":
            Crew.lab(c)
            if (c.show)
                ShareFlow.showCrew(c.show, c.tab || "changes")
            break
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
