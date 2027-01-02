import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../people/PeopleLinks.js" as PeopleLinks
import "../Format.js" as Format

// Friends on the left: what waits for an answer, then who is playing, online and offline. The one who is picked fills
// the right: the pack they are in with them standing in it and the way to join, what you two have together, what they
// did lately and the packs you both play. Under it is everything you share. Friends go by Minecraft name through the
// Portal account; shared packs are kept on Modrinth and need a Modrinth session. Without the Portal service built in,
// both run on Modrinth as before.
Item {
    id: page

    signal navigate(string page, var args)

    readonly property int gutter: 28
    readonly property real usable: Math.max(200, width - gutter * 2)
    readonly property bool snug: usable < 860
    readonly property int gap: snug ? 18 : 24
    // The list is as wide as a name and what they play need, whatever the window.
    readonly property real listWidth: snug ? Math.max(248, Math.min(284, usable * 0.36)) : 324
    readonly property real sideX: gutter + listWidth + gap
    readonly property real sideWidth: Math.min(1500, width - gutter - sideX)
    readonly property int leadHeight: Math.round(Math.max(290, Math.min(460, Math.min(height * 0.5, sideWidth * 0.56))))
    readonly property bool hasFriends: Friends.count > 0
    // True while the list is driven from the keyboard; shows the focus ring.
    property bool keyNav: false
    property int recentShown: 4
    property string foundPack: ""

    // Friends through the Portal account, by Minecraft name. Otherwise through Modrinth.
    // Portal's own friends, and every state on the way to them: where this build has the Portal account,
    // nobody without friends on screen is sent to Modrinth for them.
    readonly property bool portal: Friends.source === "portal" || (Together.available && !Friends.signedIn)
    readonly property string joinId: Social.bestJoin(Friends.all, f => Library.byId(f.instanceId))

    // ---- The friend who is picked

    property string pickedId: ""
    // Chosen by the player, not by the page: then it stays, whoever comes online.
    property bool byHand: false
    readonly property var picked: Friends.all.length >= 0 && pickedId.length > 0 ? Friends.byId(pickedId) : null

    // Whoever is worth joining most, else the first in the list.
    function bestPick() {
        if (joinId.length > 0)
            return joinId
        for (let i = 0; i < view.rows.count; i++) {
            const r = view.rows.get(i)
            // The rows can still have somebody who was removed a moment ago.
            if (r.kind === "friend" && Friends.byId(r.userId))
                return r.userId
        }
        return Friends.all.length > 0 ? Friends.all[0].userId : ""
    }
    function pick(userId, hand) {
        if (hand)
            byHand = true
        if (pickedId === userId)
            return
        pickedId = userId
        side.contentY = 0
    }
    // The keyboard starts where the picture is.
    onPickedIdChanged: {
        knownId.length === 0 ? knownId = pickedId : rest.restart()
        Qt.callLater(() => {
            const at = pickedId.length > 0 ? view.indexOfUser(pickedId) : -1
            if (at >= 0 && at !== list.currentIndex)
                list.currentIndex = at
        })
    }
    // Somebody is always in the picture. It changes by itself only when that friend is gone, or nobody chose yet and
    // the page is not being looked at.
    function settle() {
        if (!Friends.signedIn || !hasFriends) {
            pickedId = ""
            byHand = false
        } else if (!Friends.byId(pickedId)) {
            byHand = false
            pickedId = bestPick()
        }
    }
    Connections {
        target: Friends
        function onChanged() { page.settle() }
        function onSessionChanged() {
            page.pickedId = ""
            page.settle()
            // Signed in while the page is open: what friends did lately was not asked for yet.
            if (page.visible && Friends.source === "portal")
                People.loadLately()
        }
    }

    // What takes asking for, such as a profile, waits until the keys rest on somebody.
    property string knownId: ""
    Timer {
        id: rest
        interval: 160
        onTriggered: page.knownId = page.pickedId
    }
    readonly property var knownPerson: Friends.all.length >= 0 && knownId.length > 0 ? Friends.byId(knownId) : null
    PlayerProfile {
        id: player
        uuid: page.knownPerson ? page.knownPerson.minecraftUuid || "" : ""
        watching: page.visible && !page.covered
    }

    // The friend whose profile lies over the page, if any.
    property string profileId: ""
    property bool profileByKey: false
    // Once the profile is fully in, what is under it is not drawn or reachable.
    readonly property bool covered: profileLoader.item !== null && profileLoader.item.reveal >= 1

    function openProfile(userId, byKey) {
        if (!Friends.signedIn || userId.length === 0)
            return
        // A friend on Portal has a profile of their own; this page's is for friends from Modrinth.
        if (Friends.source === "portal") {
            People.open(userId, (Friends.byId(userId) || {}).name || "")
            return
        }
        profileByKey = byKey === true
        profileId = userId
    }

    // The page was asked for again while it shows: the list, not a profile.
    function showTop() {
        if (profileId.length > 0)
            closeProfile()
        side.contentY = 0
    }

    // Back to the list, with the keyboard on the friend whose profile it was when it came from there.
    function closeProfile() {
        const id = profileId
        const byKey = profileByKey
        profileId = ""
        Qt.callLater(() => {
            if (byKey) {
                page.landOn(id, true)
            } else if (Friends.byId(id)) {
                page.pick(id, true)
                const at = view.indexOfUser(id)
                if (at >= 0)
                    list.currentIndex = at
            }
        })
    }

    // Previous and next in the order of the whole list, round from the last to the first.
    function stepProfile(delta) {
        const all = Friends.all
        const at = all.findIndex(f => f.userId === profileId)
        if (at < 0 || all.length < 2)
            return
        profileId = all[(at + delta + all.length) % all.length].userId
    }

    // Where to land when the page is opened from somewhere else: on one friend
    // (Home, the command palette) or on the field that adds one.
    property var args: ({})
    // Two turns later: the shell hands the page the keyboard a turn after it shows it,
    // and landing on a friend has to come after that.
    onArgsChanged: Qt.callLater(() => Qt.callLater(page.applyArgs))

    function applyArgs() {
        const a = args || {}
        if (!Friends.signedIn)
            return
        if (a.add === true) {
            addPopup.open()
        } else if (a.invite === true) {
            side.contentY = Math.max(0, Math.min(side.contentHeight - side.height, shared.y + inviteLink.y - 60))
            inviteLink.focusField()
        } else if (a.profile !== undefined) {
            openProfile(String(a.profile), false)
        } else if (a.userId !== undefined) {
            landOn(String(a.userId), true)
        }
    }

    // Picks a friend, puts the keyboard on their row and brings it into view. A friend in a
    // folded group is found by unfolding the groups once.
    function landOn(userId, unfold) {
        if (!Friends.byId(userId))
            return
        pick(userId, true)
        const at = view.indexOfUser(userId)
        if (at >= 0) {
            list.goTo(at)
            page.keyNav = true
            grip.forceActiveFocus()
            return
        }
        if (!unfold)
            return
        let opened = false
        for (let i = 0; i < view.rows.count; i++) {
            const r = view.rows.get(i)
            if (r.kind === "header" && r.folded) {
                view.setFolded(r.section, false)
                opened = true
            }
        }
        if (opened)
            Qt.callLater(() => page.landOn(userId, false))
    }

    // Where the page is, for when it is put away while nobody can see the window.
    function keep() {
        if (profileId.length > 0 || inviteLink.typed.length > 0)
            return null
        return { search: search.text, picked: pickedId, byHand: byHand, recentShown: recentShown, foundPack: foundPack, listAt: listBack.place(), sideAt: sideBack.place() }
    }
    function takeBack(kept) {
        search.text = kept.search
        recentShown = kept.recentShown
        foundPack = kept.foundPack
        if (kept.picked.length > 0 && Friends.byId(kept.picked)) {
            byHand = kept.byHand
            pickedId = kept.picked
        }
        listBack.go(kept.listAt)
        sideBack.go(kept.sideAt)
    }
    ScrollBack {
        id: listBack
        view: list
    }
    ScrollBack {
        id: sideBack
        view: side
    }

    function looked() {
        ShareFlow.friendsVisible = visible
        Friends.pageShown = visible
        // Come back to: whoever is worth joining now, unless the player chose somebody.
        if (visible && !byHand && Friends.signedIn && hasFriends)
            pickedId = bestPick()
        if (visible && Friends.source === "portal")
            People.loadLately()
    }
    onVisibleChanged: looked()
    Component.onCompleted: {
        settle()
        looked()
        Qt.callLater(page.offerFriend)
    }

    readonly property bool canOffer: Friends.signedIn && ShareFlow.pendingFriend.length > 0
    onCanOfferChanged: if (canOffer) Qt.callLater(page.offerFriend)

    function offerFriend() {
        const name = ShareFlow.pendingFriend
        if (name.length === 0 || !Friends.signedIn)
            return
        ShareFlow.pendingFriend = ""
        addPopup.open()
        addPopup.fill(name)
    }
    // At shutdown the singleton can already be gone.
    Component.onDestruction: {
        try {
            ShareFlow.friendsVisible = false
            Friends.pageShown = false
        } catch (e) {
        }
    }

    function focusSearch() {
        search.forceActiveFocus()
        search.selectAll()
    }

    // For scripted runs: what has keyboard focus, where it sits on the page, and how far each column has scrolled.
    function probe() {
        const win = page.Window.window
        const item = win ? win.activeFocusItem : null
        const out = {
            minecraft: { profiles: Friends.all.map(f => ({ userId: f.userId, name: f.minecraftName || "", uuid: f.minecraftUuid || "" })), recent: Friends.recentPlayers, matches: view.matchCount },
            profile: profileLoader.item ? profileLoader.item.probe() : null,
            picked: pickedId, lead: page.picked ? lead.probe() : null, between: page.picked ? between.probe() : null, focus: ""
        }
        if (!item)
            return out
        const at = item.mapToItem(page, 0, 0)
        return Object.assign(out, {
            focus: item.objectName.length > 0 ? item.objectName : String(item.Accessible.name) + " " + String(item).split("(")[0],
            y: Math.round(at.y), h: Math.round(item.height), top: header.height, bottom: page.height,
            listY: Math.round(list.contentY), sideY: Math.round(side.contentY)
        })
    }

    function rowAt(index) {
        return index >= 0 && index < view.rows.count ? view.rows.get(index) : null
    }

    function showMenuFor(userId, anchor, x, y) {
        rowMenu.friend = Friends.byId(userId)
        if (rowMenu.friend)
            rowMenu.popup(anchor, x, y)
    }

    // The pack itself when it is known, else whatever goes by that name.
    function find(title, publicPack) {
        if (publicPack && Together.openPack({ pack: publicPack }))
            return
        page.navigate("discover", { type: "modpack", query: title })
    }

    function showInviteMenu(userId, anchor, x, y) {
        inviteMenu.friend = Friends.byId(userId)
        if (inviteMenu.friend)
            inviteMenu.popup(anchor, x, y)
    }

    function askRemove(index) {
        const r = rowAt(index)
        if (!r || r.kind !== "friend")
            return
        removeDialog.friend = Friends.byId(r.userId)
        removeDialog.open()
    }

    function activate(index) {
        const r = rowAt(index)
        if (!r)
            return
        if (r.kind === "header")
            view.setFolded(r.section, !r.folded)
        else
            page.openProfile(r.userId, true)
    }

    // J on a row: join what they are playing, when that can be done.
    function joinRow(index) {
        const r = rowAt(index)
        if (r && r.kind === "friend" && Friends.canJoin(Friends.byId(r.userId)))
            Friends.join(r.userId)
    }

    // Someone you met in a game: the friend they are, or one to ask. Friends from Modrinth are linked to them by hand.
    function openMet(met) {
        const known = Friends.byId(met.friendId || "") || (page.portal ? Friends.all.find(f => f.minecraftUuid === met.uuid || f.name.toLowerCase() === met.name.toLowerCase()) : null)
        if (known) {
            page.landOn(known.userId, true)
        } else if (page.portal) {
            People.open(met.uuid, met.name)
        } else {
            minecraftDialog.friendId = met.friendId || ""
            minecraftDialog.playerName = met.name
            minecraftDialog.playerUuid = met.uuid
            minecraftDialog.open()
        }
    }

    WinterSnow {
        lies: false
    }

    FriendsView {
        id: view
        search: search.text
        lead: page.joinId
        people: true
    }

    Menu {
        id: rowMenu

        property var friend: null

        MenuItem {
            objectName: "friendViewProfile"
            text: qsTr("View profile")
            iconName: "user-round"
            onTriggered: page.openProfile(rowMenu.friend.userId, false)
        }
        MenuItem {
            objectName: "friendMessage"
            visible: Chat.on && page.portal
            enabled: visible
            text: qsTr("Message")
            iconName: "message-circle"
            onTriggered: Chat.open(rowMenu.friend.userId)
        }
        MenuItem {
            objectName: "friendFavorite"
            text: rowMenu.friend && rowMenu.friend.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            iconName: "star"
            onTriggered: Friends.notes.setFavorite(rowMenu.friend.userId, !rowMenu.friend.favorite)
        }
        MenuItem {
            objectName: "friendNotes"
            text: qsTr("Name and labels...")
            iconName: "tag"
            onTriggered: notesDialog.edit(rowMenu.friend)
        }
        MenuItem {
            objectName: "friendBell"
            visible: page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: rowMenu.friend && rowMenu.friend.bell ? qsTr("Stop telling me about their world") : qsTr("Tell me when I can join their world")
            iconName: rowMenu.friend && rowMenu.friend.bell ? "bell-off" : "bell"
            onTriggered: page.setBell(rowMenu.friend, !rowMenu.friend.bell)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "friendInviteToPack"
            text: qsTr("Invite to a pack...")
            iconName: "send"
            onTriggered: {
                inviteMenu.friend = rowMenu.friend
                inviteMenu.popup(rowMenu.parent, rowMenu.x, rowMenu.y)
            }
        }
        MenuItem {
            objectName: "friendInviteToWorld"
            visible: page.portal && Together.hosting && rowMenu.friend !== null && rowMenu.friend.presence !== "offline"
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Invite to your world")
            iconName: "door-open"
            onTriggered: Together.inviteToWorld(rowMenu.friend.userId, rowMenu.friend.name)
        }
        MenuSeparator {
            // Only where the Modrinth items follow: under Portal the next line is the one before Block.
            visible: !page.portal
            height: visible ? implicitHeight : 0
        }
        MenuItem {
            visible: !page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Modrinth profile")
            iconName: "external-link"
            onTriggered: App.openExternal("https://modrinth.com/user/" + encodeURIComponent(rowMenu.friend.name))
        }
        MenuItem {
            visible: !page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: rowMenu.friend && (rowMenu.friend.minecraftUuid || "").length > 0 ? qsTr("Change linked Minecraft account...") : qsTr("Link Minecraft account...")
            iconName: "link"
            onTriggered: {
                minecraftDialog.friendId = rowMenu.friend.userId
                minecraftDialog.playerName = ""
                minecraftDialog.playerUuid = ""
                minecraftName.text = rowMenu.friend.minecraftName || ""
                minecraftDialog.open()
            }
        }

        MenuItem {
            text: qsTr("Unlink Minecraft account")
            iconName: "unlink"
            visible: !page.portal && rowMenu.friend !== null && (rowMenu.friend.minecraftUuid || "").length > 0
            height: visible ? implicitHeight : 0
            enabled: visible
            onTriggered: Friends.unlinkMinecraft(rowMenu.friend.userId)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "friendBlock"
            visible: page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Block...")
            iconName: "ban"
            destructive: true
            onTriggered: {
                blockDialog.friend = rowMenu.friend
                blockDialog.open()
            }
        }
        MenuItem {
            text: qsTr("Remove friend...")
            iconName: "user-minus"
            destructive: true
            onTriggered: {
                removeDialog.friend = rowMenu.friend
                removeDialog.open()
            }
        }
    }

    // Switched on, it says what will happen, because nothing on the page shows it until it does.
    function setBell(friend, on) {
        Friends.notes.setBell(friend.userId, on)
        if (on)
            App.toast("info", qsTr("You'll be told when you can join %1's world").arg(friend.name), qsTr("Not while you're in a game yourself."))
    }

    FriendNotesDialog {
        id: notesDialog
    }

    Menu {
        id: playerMenu

        property var player: null

        MenuItem {
            objectName: "playerHide"
            text: qsTr("Don't show this player")
            iconName: "eye-off"
            onTriggered: Friends.hidePlayer(playerMenu.player.uuid, playerMenu.player.name)
        }
    }

    Menu {
        id: inviteMenu

        property var friend: null
        readonly property var owned: Sharing.packs.filter(p => p.role === "owner")

        MenuItem {
            visible: inviteMenu.owned.length === 0
            height: visible ? implicitHeight : 0
            enabled: false
            text: qsTr("You are not sharing a pack yet")
        }
        // One item sits above the packs, hence the + 1.
        Instantiator {
            model: inviteMenu.owned

            delegate: MenuItem {
                required property var modelData
                readonly property bool joined: inviteMenu.friend !== null && modelData.members.some(m => m.userId === inviteMenu.friend.userId || m.friendId === inviteMenu.friend.userId)
                readonly property bool asked: inviteMenu.friend !== null && modelData.pending.some(m => m.userId === inviteMenu.friend.userId)
                text: Social.clip(modelData.name, 34)
                iconName: joined ? "check" : "send"
                shortcut: joined ? qsTr("Joined") : asked ? qsTr("Invited") : ""
                enabled: !joined && !asked
                onTriggered: page.inviteTo(modelData, inviteMenu.friend)
            }
            onObjectAdded: (index, object) => inviteMenu.insertItem(index + 1, object)
            onObjectRemoved: (index, object) => inviteMenu.removeItem(object)
        }
        MenuSeparator {}
        MenuItem {
            text: inviteMenu.owned.length === 0 ? qsTr("Share an instance") : qsTr("Share another instance")
            iconName: "plus"
            onTriggered: ShareFlow.share(null)
        }
    }

    // A row's own buttons go away with the row's highlight, so a menu opened from one of them from the
    // keyboard can come back to nothing: then the keyboard goes back to the rows.
    function regainList() {
        const win = page.Window.window
        const item = win ? win.activeFocusItem : null
        if (page.keyNav && list.visible && (item === null || item === win.contentItem))
            grip.forceActiveFocus()
    }
    Connections {
        target: rowMenu
        function onClosed() {
            page.regainList()
        }
    }
    Connections {
        target: inviteMenu
        function onClosed() {
            page.regainList()
        }
    }

    function inviteTo(pack, friend) {
        if (pack && friend)
            privateAsk.ask(pack, () => Sharing.invite(pack, [friend.userId]))
    }

    SharePrivateAsk {
        id: privateAsk
    }

    Dialog {
        id: removeDialog

        property var friend: null

        title: friend ? qsTr("Remove %1 from your friends?").arg(friend.name) : ""
        subtitle: qsTr("You stop seeing each other online. Packs you share with them stay shared. You can undo this in the message that appears. After that, you have to send a new request.")
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: removeDialog.close()
            },
            Button {
                objectName: "removeConfirm"
                variant: "danger"
                iconName: "user-minus"
                text: qsTr("Remove")
                onClicked: {
                    Friends.remove(removeDialog.friend.userId)
                    removeDialog.close()
                }
            }
        ]
    }

    Dialog {
        id: blockDialog

        property var friend: null

        title: friend ? qsTr("Block %1?").arg(friend.name) : ""
        subtitle: qsTr("They're removed from your friends list and can't send you requests, see when you're online or ask to join your world. They aren't told. You can undo it in Settings, under Account.")
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: blockDialog.close()
            },
            Button {
                objectName: "blockConfirm"
                variant: "danger"
                iconName: "ban"
                text: qsTr("Block")
                onClicked: {
                    Together.block(blockDialog.friend.userId, blockDialog.friend.name)
                    blockDialog.close()
                }
            }
        ]
    }

    Dialog {
        id: minecraftDialog
        property string friendId: ""
        property string playerName: ""
        property string playerUuid: ""
        title: qsTr("Link Minecraft profile")
        onOpened: {
            if (playerName.length > 0)
                minecraftFriend.currentIndex = Friends.all.findIndex(f => f.userId === friendId)
        }
        subtitle: playerName.length > 0 ? qsTr("Choose the friend who plays as %1.").arg(playerName)
                                       : qsTr("Enter this friend's Minecraft Java username. Portal remembers their UUID and skin.")
        TextField {
            id: minecraftName
            width: parent.width
            visible: minecraftDialog.playerName.length === 0
            placeholderText: qsTr("Minecraft username")
            maximumLength: 16
        }
        Select {
            id: minecraftFriend
            width: parent.width
            visible: minecraftDialog.playerName.length > 0
            model: Friends.all
            textRole: "name"
            displayText: currentIndex >= 0 ? currentText : qsTr("Choose a friend")
        }
        actions: [
            Button { text: qsTr("Cancel"); onClicked: minecraftDialog.close() },
            Button {
                text: qsTr("Link profile")
                enabled: minecraftDialog.playerName.length > 0 ? minecraftFriend.currentIndex >= 0 : minecraftName.text.trim().length > 0
                onClicked: {
                    const id = minecraftDialog.playerName.length > 0 ? Friends.all[minecraftFriend.currentIndex].userId : minecraftDialog.friendId
                    Friends.linkMinecraft(id, minecraftDialog.playerName || minecraftName.text, minecraftDialog.playerUuid)
                    minecraftDialog.close()
                }
            }
        ]
    }

    Menu {
        id: accountMenu
        MenuItem {
            enabled: false
            text: page.portal ? qsTr("Your Minecraft account, on Portal") : qsTr("Signed in to Modrinth")
        }
        MenuItem {
            objectName: "accountProfile"
            visible: page.portal
            enabled: visible
            text: qsTr("Your profile")
            iconName: "user-round"
            onTriggered: People.open(People.myId, People.myName)
        }
        MenuItem {
            objectName: "findPlayerButton"
            text: qsTr("Find a player")
            iconName: "user-search"
            onTriggered: People.findPlayer()
        }
        MenuItem {
            objectName: "accountFollows"
            visible: page.portal
            enabled: visible
            text: qsTr("Who you follow")
            iconName: "users"
            onTriggered: followsLists.open()
        }
        MenuItem {
            objectName: "accountSettings"
            visible: page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Account settings")
            iconName: "settings"
            onTriggered: page.navigate("settings", { section: "portal" })
        }
        MenuItem {
            visible: page.portal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Open my account on the website")
            iconName: "external-link"
            onTriggered: Together.openWebsite()
        }
        MenuItem {
            visible: Friends.packsSignedIn
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Open my Modrinth profile")
            iconName: "external-link"
            onTriggered: App.openExternal("https://modrinth.com/user/" + encodeURIComponent(Friends.packsMe.name))
        }
        MenuSeparator {}
        MenuItem {
            objectName: "modrinthConnect"
            visible: page.portal && !Friends.packsSignedIn
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Connect Modrinth for shared packs")
            iconName: "link"
            onTriggered: Together.connectModrinth()
        }
        MenuItem {
            visible: Friends.packsSignedIn
            height: visible ? implicitHeight : 0
            enabled: visible
            text: page.portal ? qsTr("Disconnect Modrinth") : qsTr("Sign out of Modrinth")
            iconName: "log-out"
            onTriggered: page.portal ? Together.disconnectModrinth() : Friends.signOut()
        }
    }    LazyDialog {
        id: followsLists
        dialog: FollowsDialog {
            id: followsDialog
            onChooseRequested: page.navigate("settings", { section: "portal", row: "profile" })
        }
    }

    // ---- Left: the friends

    Item {
        id: header
        x: page.gutter
        width: page.listWidth
        height: (search.visible ? search.y + search.height : search.y - 10) + (labels.visible ? 46 : 10)
        z: 2
        visible: Friends.signedIn && !page.covered

        Label {
            id: title
            y: 20
            width: Math.min(implicitWidth, parent.width - 90)
            text: qsTr("Friends")
            role: "display"
        }
        IconButton {
            id: accountButton
            objectName: "friendsAccount"
            anchors.right: addButton.left
            anchors.rightMargin: 4
            anchors.verticalCenter: addButton.verticalCenter
            iconName: "ellipsis"
            tip: qsTr("More")
            onClicked: accountMenu.popup(accountButton, 0, accountButton.height + 6)
        }
        Button {
            id: addButton
            objectName: "addFriendButton"
            // Its icon alone where the words have no room beside the name of the page.
            readonly property bool words: title.implicitWidth + 12 + accountButton.width + 4 + besideWords + addWord.implicitWidth + 30 <= header.width
            anchors.right: parent.right
            y: 24
            iconName: "user-plus"
            text: words ? addWord.text : ""
            tip: words ? "" : addWord.text
            onClicked: addPopup.opened ? addPopup.close() : addPopup.open()

            Label {
                id: addWord
                visible: false
                text: qsTr("Add friend")
                role: "strong"
            }
            AddFriendPopup {
                id: addPopup
                x: Math.max(-header.x - addButton.x + 12, addButton.width - width)
                y: addButton.height + 8
            }
        }
        SearchField {
            id: search
            objectName: "friendSearch"
            // Nobody to search yet. With friends through Portal it finds any player.
            visible: page.portal || page.hasFriends
            y: 72
            width: parent.width
            placeholderText: page.portal ? qsTr("Search friends or any player") : qsTr("Search friends")
            Keys.onDownPressed: page.enterList()
            onAccepted: {
                if (view.matchCount === 0 && lookUp.visible)
                    People.lookUp(lookUp.typed)
                else
                    page.enterList()
            }
        }
        // Once there is something to choose from: favourites and the player's own labels. One line that is walked
        // sideways, so many labels never push the list down.
        ListView {
            id: labels
            objectName: "friendLabels"
            readonly property var names: (Friends.notes.favorites > 0 ? ["*"] : []).concat(Friends.notes.labels)
            // The label that was chosen is gone from everybody: back to everybody, not to an empty list.
            onNamesChanged: if (view.label.length > 0 && !names.includes(view.label)) view.label = ""

            visible: page.hasFriends && names.length > 0
            y: search.y + search.height + 8
            width: parent.width
            height: 32
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: names

            delegate: Chip {
                required property string modelData
                objectName: "labelFilter-" + modelData
                quiet: true
                iconName: modelData === "*" ? "star" : ""
                text: modelData === "*" ? qsTr("Favorites") : modelData
                checked: view.label === modelData
                onActiveFocusChanged: if (activeFocus) labels.positionViewAtIndex(labels.names.indexOf(modelData), ListView.Contain)
                onClicked: {
                    view.label = view.label === modelData ? "" : modelData
                    checked = Qt.binding(() => view.label === modelData)
                }
            }
        }
    }

    // Down from the search: onto the first friend it found, who comes into the picture.
    function enterList() {
        const at = list.nextFriend(-1, 1)
        if (at < 0)
            return
        page.keyNav = true
        grip.forceActiveFocus()
        list.show(at)
    }

    ListView {
        id: list
        objectName: "friendsList"
        visible: Friends.signedIn && !page.covered
        x: page.gutter - 8
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.listWidth + 16
        clip: true
        bottomMargin: 28
        model: view.rows
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false

        // What has the keyboard for the rows, at the place of the one it is on. The list itself could not: the buttons
        // over and under the friends are in it too.
        Item {
            id: grip
            objectName: "friendsKeys"
            // It moves between the rows with a controller too, and hands Right on to the picture. A controller's press
            // reaches this item alone, so it is passed on.
            readonly property bool padArrows: true
            Keys.forwardTo: [list]
            y: list.currentItem ? list.currentItem.y : 0
            width: list.width
            height: list.currentItem ? list.currentItem.height : 1
            focus: true
            activeFocusOnTab: page.hasFriends
            onActiveFocusChanged: if (activeFocus) page.keyNav = true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Friends")
        }

        SmoothWheel {
            flickable: list
        }
        ScrollGuard {
            flickable: list
            snapRest: false
        }
        ScrollBar.vertical: ScrollBar {}

        // Rows travel to their new place when someone's status changes.
        move: Transition {
            enabled: view.settled
            NumberAnimation { properties: "y"; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        moveDisplaced: Transition {
            enabled: view.settled
            NumberAnimation { properties: "y"; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        add: Transition {
            enabled: view.settled
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        }
        addDisplaced: Transition {
            enabled: view.settled
            NumberAnimation { properties: "y"; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        remove: Transition {
            enabled: view.settled
            NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
        }
        removeDisplaced: Transition {
            enabled: view.settled
            NumberAnimation { properties: "y"; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        // The next friend that way, over the headings; -1 past the end.
        function nextFriend(from, by) {
            for (let i = from + by; i >= 0 && i < list.count; i += by) {
                if (page.rowAt(i).kind === "friend")
                    return i
            }
            return -1
        }
        function goTo(index) {
            list.currentIndex = index
            // The name of a group comes into view with the first of it.
            const above = page.rowAt(index - 1)
            if (above && above.kind === "header")
                list.positionViewAtIndex(index - 1, ListView.Contain)
            list.positionViewAtIndex(index, ListView.Contain)
        }
        // Going over the list with the keys shows each friend, as a click does.
        function show(index) {
            list.goTo(index)
            const row = page.rowAt(index)
            if (row && row.kind === "friend")
                page.pick(row.userId, true)
        }

        Keys.onPressed: event => {
            const focused = list.Window.activeFocusItem
            // Enter, the arrows and the letters belong to whatever inside the list has the keyboard.
            if (focused && focused !== grip)
                return
            const last = list.count - 1
            page.keyNav = true
            if (event.key === Qt.Key_Down) {
                if (list.currentIndex >= last)
                    return
                list.show(list.currentIndex + 1)
            } else if (event.key === Qt.Key_Up) {
                if (list.currentIndex <= 0)
                    search.forceActiveFocus()
                else
                    list.show(list.currentIndex - 1)
            } else if (event.key === Qt.Key_Right && page.picked) {
                lead.focusFirst()
            } else if (event.key === Qt.Key_Home) {
                list.show(0)
            } else if (event.key === Qt.Key_End) {
                list.show(last)
            } else if (event.key === Qt.Key_PageDown) {
                list.show(Math.min(last, list.currentIndex + 8))
            } else if (event.key === Qt.Key_PageUp) {
                list.show(Math.max(0, list.currentIndex - 8))
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                if (!event.isAutoRepeat)
                    page.activate(list.currentIndex)
            } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                const row = page.rowAt(list.currentIndex)
                if (row && row.kind === "friend")
                    page.showMenuFor(row.userId, list.itemAtIndex(list.currentIndex), 60, 46)
            } else if (event.key === Qt.Key_Delete) {
                page.askRemove(list.currentIndex)
            } else if (event.key === Qt.Key_J) {
                page.joinRow(list.currentIndex)
            } else if (event.key === Qt.Key_I) {
                const row = page.rowAt(list.currentIndex)
                if (row && row.kind === "friend")
                    page.showInviteMenu(row.userId, list.itemAtIndex(list.currentIndex), 60, 46)
            } else {
                return
            }
            event.accepted = true
        }

        // What waits on top can come in after the friends: a list that stands at its beginning stays there.
        property real headWas: 0
        function headMoved(now) {
            const atTop = list.contentY <= list.originY + 2 || list.contentY <= 2 - list.headWas
            list.headWas = now
            if (atTop && !list.moving)
                Qt.callLater(list.positionViewAtBeginning)
        }

        header: Column {
            onHeightChanged: list.headMoved(height)
            x: 8
            width: page.listWidth
            topPadding: 2
            bottomPadding: visibleChildren.length > 0 ? 6 : 0
            spacing: 8

            // A friend at the door, the way into a friend's world, invites, and your own world.
            TogetherPanel {
                objectName: "togetherPanel"
                shownId: page.pickedId
                visible: any
                width: parent.width
            }
            FriendWaiting {
                objectName: "friendWaiting"
                foundPack: page.foundPack
                width: parent.width
                portal: page.portal
                limit: page.height < 640 ? 1 : 2
                onNavigate: (name, args) => page.navigate(name, args)
            }
        }

        delegate: Item {
            id: slot

            required property int index
            required property string kind
            required property string section
            required property int count
            required property bool folded
            required property string userId
            required property string name
            required property string minecraftName
            required property string minecraftUuid
            required property string avatar
            required property string presence
            required property string playing
            required property string instanceId
            required property string inviteId
            required property double lastSeen
            required property double flashAt
            required property string world
            required property bool idle
            required property bool gone
            required property string nick
            required property bool favorite
            required property bool bell

            readonly property bool current: ListView.isCurrentItem && grip.activeFocus && page.keyNav

            width: list.width
            height: kind === "header" ? (index > 0 ? 46 : 38) : 50

            ListView.onReused: opacity = 1
            // A list hands the keyboard to the row it goes to. It stays with the grip.
            onActiveFocusChanged: {
                if (!activeFocus)
                    return
                const shown = page.keyNav
                grip.forceActiveFocus()
                page.keyNav = shown
            }

            Loader {
                active: slot.kind === "header"
                width: parent.width
                height: parent.height
                sourceComponent: FriendSectionHeader {
                    title: slot.name
                    count: slot.count
                    folded: slot.folded
                    current: slot.current
                    onToggled: {
                        list.currentIndex = slot.index
                        view.setFolded(slot.section, !slot.folded)
                    }
                }
            }
            Loader {
                active: slot.kind === "friend"
                width: parent.width
                height: parent.height
                sourceComponent: FriendPick {
                    objectName: "friend-" + slot.userId
                    userId: slot.userId
                    name: slot.name
                    nick: slot.nick
                    minecraftName: slot.minecraftName
                    minecraftUuid: slot.minecraftUuid
                    avatar: slot.avatar
                    presence: slot.presence
                    playing: slot.playing
                    world: slot.world
                    idle: slot.idle
                    gone: slot.gone
                    favorite: slot.favorite
                    bell: slot.bell
                    lastSeen: slot.lastSeen
                    flashAt: slot.flashAt
                    joinable: slot.presence === "playing" && ((slot.world.length > 0 && Together.canJoinWorlds) || slot.inviteId.length > 0
                              || (slot.instanceId.length > 0 && Library.revision >= 0 && Library.byId(slot.instanceId) !== null))
                    chosen: slot.userId === page.pickedId
                    current: slot.current
                    menuOpen: rowMenu.opened && rowMenu.friend !== null && rowMenu.friend.userId === slot.userId
                    onPicked: {
                        list.currentIndex = slot.index
                        grip.forceActiveFocus()
                        page.keyNav = false
                        page.pick(slot.userId, true)
                    }
                    onProfileRequested: page.openProfile(slot.userId, false)
                    onMenuRequested: (x, y) => page.showMenuFor(slot.userId, slot, x, y)
                }
            }
        }

        footer: Column {
            id: foot
            x: 8
            width: page.listWidth
            spacing: 6

            component Heading: Item {
                property string title: ""
                property int count: 0
                width: foot.width
                height: 46
                Label {
                    id: headingName
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
                    width: Math.min(implicitWidth, parent.width - 30)
                    text: parent.title
                    role: "title"
                    Accessible.role: Accessible.Heading
                }
                Label {
                    visible: parent.count > 0
                    anchors.left: headingName.right
                    anchors.leftMargin: 8
                    anchors.baseline: headingName.baseline
                    text: parent.count
                    role: "title"
                    font.weight: Font.Normal
                    tabular: true
                    color: Theme.textDim
                }
            }
            component Quiet: Label {
                width: foot.width
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }

            // The first list after signing in is on its way: the shape of a few rows, not "No friends yet".
            Repeater {
                model: Friends.loading && !Friends.unreached && !page.hasFriends ? 6 : 0

                Item {
                    required property int index
                    objectName: "friendsLoading"
                    width: foot.width
                    height: 44
                    opacity: 1 - index * 0.14
                    Accessible.role: Accessible.StaticText
                    Accessible.name: index === 0 ? qsTr("Loading your friends") : ""
                    Accessible.ignored: index > 0

                    Skeleton { y: 3; width: 38; height: 38; radius: Theme.radius }
                    Skeleton { x: 49; y: 9; width: 100 + (parent.index * 37) % 70; height: 10 }
                    Skeleton { x: 49; y: 28; width: 60 + (parent.index * 53) % 60; height: 8 }
                }
            }

            // The search found none of your friends, or it could also be somebody else's name.
            Column {
                objectName: "friendsNobody"
                visible: page.hasFriends && (view.matchCount === 0 || lookUp.visible)
                width: parent.width
                topPadding: 10
                spacing: 12

                Quiet {
                    visible: view.matchCount === 0
                    text: search.text.length === 0 ? qsTr("No friends to show") : view.label.length > 0 ? qsTr("No friends here match \"%1\"").arg(search.text) : qsTr("No friends match \"%1\"").arg(search.text)
                }
                Flow {
                    width: parent.width
                    spacing: 8

                    Button {
                        id: lookUpButton
                        objectName: "searchLookUp"
                        visible: lookUp.visible
                        iconName: "user-round"
                        text: qsTr("Open %1's profile").arg(lookUp.typed)
                        onClicked: People.lookUp(lookUp.typed)
                    }
                    Button {
                        objectName: "searchAdd"
                        visible: lookUp.visible
                        iconName: "user-plus"
                        text: qsTr("Add as a friend")
                        onClicked: {
                            addPopup.open()
                            addPopup.fill(lookUp.typed)
                        }
                    }
                    Button {
                        visible: view.matchCount === 0
                        text: qsTr("Show everybody")
                        onClicked: {
                            view.label = ""
                            search.clear()
                        }
                    }
                }
            }

            Quiet {
                visible: !page.hasFriends && !Friends.loading && !Friends.unreached
                topPadding: 8
                text: Friends.recentPlayers.length > 0 ? qsTr("No friends yet.") : qsTr("No friends yet. Players you meet in your game show up here too.")
            }

            // The ones you asked.
            Heading {
                visible: Friends.outgoing.length > 0 && search.text.length === 0
                title: qsTr("Requests you sent")
                count: Friends.outgoing.length
            }
            Repeater {
                model: search.text.length === 0 ? Friends.outgoing : []

                Item {
                    id: sent
                    required property var modelData
                    objectName: "sent-" + modelData.userId
                    width: foot.width
                    height: 44

                    FriendAvatar {
                        id: sentFace
                        anchors.verticalCenter: parent.verticalCenter
                        size: 34
                        name: sent.modelData.name
                        image: String(sent.modelData.avatar)
                        minecraftUuid: page.portal ? sent.modelData.userId : ""
                        bust: page.portal
                        opacity: 0.7
                    }
                    Column {
                        x: 46
                        anchors.verticalCenter: parent.verticalCenter
                        width: cancelSent.x - x - 6
                        Label {
                            width: parent.width
                            text: sent.modelData.name
                            role: "strong"
                            color: Theme.textMuted
                        }
                        Label {
                            width: parent.width
                            text: qsTr("You asked %1").arg(Social.ago(sent.modelData.sentAt))
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                    Button {
                        id: cancelSent
                        objectName: "requestCancel-" + sent.modelData.userId
                        anchors.right: parent.right
                        anchors.rightMargin: -rightPadding + 8
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Cancel")
                        Accessible.name: qsTr("Cancel request to %1").arg(sent.modelData.name)
                        onClicked: Friends.cancelRequest(sent.modelData.userId)
                    }
                }
            }

            // Minecraft players seen in your game.
            Heading {
                visible: metRows.count > 0
                title: qsTr("Played with recently")
            }
            Repeater {
                id: metRows
                // Whoever is a friend already is in the list above.
                readonly property var people: search.text.length > 0 ? [] : Friends.recentPlayers.filter(p => !(p.friendId && Friends.byId(p.friendId)) && !(page.portal && Friends.all.some(f => f.minecraftUuid === p.uuid)))
                model: people.slice(0, page.recentShown)

                Item {
                    id: met
                    required property var modelData
                    objectName: "recent-player-" + modelData.uuid
                    width: foot.width
                    height: 48
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name
                    Accessible.description: qsTr("Seen %1").arg(Social.ago(modelData.lastSeen))
                    Accessible.onPressAction: page.openMet(modelData)
                    Keys.onReturnPressed: page.openMet(modelData)
                    Keys.onEnterPressed: page.openMet(modelData)
                    Keys.onSpacePressed: page.openMet(modelData)
                    Keys.onMenuPressed: menu(40, 40)
                    function menu(x, y) {
                        playerMenu.player = modelData
                        playerMenu.popup(met, x, y)
                    }

                    HoverHandler {
                        id: overMet
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: page.openMet(met.modelData)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: eventPoint => met.menu(eventPoint.position.x, eventPoint.position.y)
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: -8
                        anchors.rightMargin: -8
                        radius: Theme.radius
                        color: overMet.hovered ? Theme.raised : "transparent"
                        FocusRing {
                            anchors.margins: 0
                            visible: met.activeFocus
                        }
                    }
                    FriendAvatar {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 38
                        name: met.modelData.name
                        minecraftUuid: met.modelData.uuid
                        bust: true
                    }
                    Column {
                        x: 49
                        anchors.verticalCenter: parent.verticalCenter
                        width: addMet.x - x - 8
                        spacing: 1
                        Label {
                            width: parent.width
                            text: met.modelData.name
                            role: "strong"
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }
                        Label {
                            width: parent.width
                            text: Format.ago(met.modelData.lastSeen)
                            color: Theme.textMuted
                        }
                    }
                    Button {
                        id: addMet
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        text: page.portal ? qsTr("Add") : qsTr("Link")
                        Accessible.name: page.portal ? qsTr("Add %1 as a friend").arg(met.modelData.name) : qsTr("Link %1 to a friend").arg(met.modelData.name)
                        onClicked: {
                            if (page.portal) {
                                addPopup.open()
                                addPopup.fill(met.modelData.name, met.modelData.uuid || "")
                            } else {
                                page.openMet(met.modelData)
                            }
                        }
                    }
                }
            }
            Button {
                visible: metRows.people.length > page.recentShown
                x: -leftPadding + 2
                text: qsTr("Show more players")
                variant: "ghost"
                size: "sm"
                onClicked: page.recentShown += 8
            }

            // Modrinth friends brought over who are not on Portal yet: here, so they are not simply gone. They
            // move into the list by themselves once they sign in to Portal with their Modrinth connected.
            Column {
                id: waitingRail
                objectName: "friendsFromModrinth"
                property bool all: false
                readonly property int shown: all ? Together.waitingFor.length : Math.min(5, Together.waitingFor.length)
                visible: page.portal && Together.waitingFor.length > 0 && search.text.length === 0
                width: foot.width
                spacing: 2

                Item {
                    width: parent.width
                    height: 46

                    SectionHeading {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 4
                        width: parent.width
                        title: qsTr("From Modrinth")
                        count: Together.waitingFor.length
                    }
                }
                Label {
                    width: parent.width
                    text: qsTr("Not on Portal yet. They're added to your friends when they sign in to Portal.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    bottomPadding: 4
                }
                Repeater {
                    model: Together.waitingFor.slice(0, waitingRail.shown)

                    Item {
                        id: waitingRow
                        required property var modelData

                        width: waitingRail.width
                        height: 36

                        Rectangle {
                            id: waitingMark
                            width: 28
                            height: 28
                            radius: Theme.radiusSm
                            color: Theme.raised
                            anchors.verticalCenter: parent.verticalCenter

                            Label {
                                anchors.centerIn: parent
                                text: String(waitingRow.modelData.name || "?").charAt(0).toUpperCase()
                                role: "small"
                                color: Theme.textDim
                            }
                        }
                        Label {
                            anchors.left: waitingMark.right
                            anchors.leftMargin: 12
                            anchors.right: waitingForget.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: waitingRow.modelData.name
                            color: Theme.textMuted
                        }
                        Button {
                            id: waitingForget
                            anchors.right: parent.right
                            anchors.rightMargin: -rightPadding
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove %1. Nothing changes on Modrinth.").arg(waitingRow.modelData.name)
                            onClicked: Together.forgetWaiting(waitingRow.modelData.provider, waitingRow.modelData.remote)
                        }
                    }
                }
                Button {
                    visible: Together.waitingFor.length > 5
                    size: "sm"
                    variant: "ghost"
                    text: waitingRail.all ? qsTr("Show fewer") : qsTr("Show all %1").arg(Together.waitingFor.length)
                    onClicked: waitingRail.all = !waitingRail.all
                }
            }
        }
    }
    // A name that could be anybody's in Minecraft, and is not a friend's.
    QtObject {
        id: lookUp
        readonly property string typed: search.text.trim()
        readonly property bool visible: page.portal && view.label.length === 0 && /^[A-Za-z0-9_]{3,16}$/.test(typed)
                                        && !Friends.all.some(f => f.name.toLowerCase() === typed.toLowerCase() || (f.minecraftName || "").toLowerCase() === typed.toLowerCase())
    }

    // ---- Right: the friend who is picked, and under them everything you share

    Flickable {
        id: side
        objectName: "friendsSide"
        // Read column by column: the list first, then this column top to bottom.
        readonly property bool keysAfterPage: true
        visible: Friends.signedIn && !page.covered
        x: page.sideX - 10
        width: page.width - x
        height: parent.height
        contentHeight: sideColumn.height + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel {
            flickable: side
        }
        ScrollGuard {
            flickable: side
            snapRest: false
        }
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: sideColumn
            x: 10
            topPadding: 24
            width: page.sideWidth
            spacing: 26

            FriendLead {
                id: lead
                objectName: "friendLead"
                visible: page.picked !== null
                width: parent.width
                height: page.leadHeight
                person: page.picked
                player: page.knownId === page.pickedId ? player : null
                met: page.knownId === page.pickedId && player.met.length > 0 ? player.met[0] : null
                portal: page.portal
                onProfileRequested: page.openProfile(page.pickedId, false)
                onInviteRequested: anchor => page.showInviteMenu(page.pickedId, anchor, 0, anchor.height + 6)
                onMenuRequested: anchor => page.showMenuFor(page.pickedId, anchor, 0, anchor.height + 6)
                onFindRequested: page.find(page.picked.playing, page.picked.publicPack)
                Keys.onPressed: event => {
                    // Left from the first button is back in the list.
                    if (event.key === Qt.Key_Left && firstButton.activeFocus) {
                        grip.forceActiveFocus()
                        event.accepted = true
                    }
                }
            }
            FriendBetween {
                id: between
                objectName: "friendBetween"
                visible: page.picked !== null && !page.picked.gone
                width: parent.width
                person: page.knownPerson
                player: player
                portal: page.portal
                onNavigate: (name, args) => page.navigate(name, args)
                onBellRequested: on => page.setBell(page.knownPerson, on)
            }

            Skeleton {
                visible: !page.hasFriends && Friends.loading && !Friends.unreached
                width: parent.width
                height: page.leadHeight
                radius: Theme.radiusLg
            }
            // Nobody could be asked who the friends are.
            EmptyState {
                objectName: "friendsUnreached"
                visible: Friends.unreached && !page.hasFriends
                width: parent.width
                height: page.leadHeight
                iconName: "cloud-off"
                title: qsTr("Portal can't be reached")
                detail: qsTr("It could be your connection or Portal's servers. Your friends show up again when Portal answers, and your games keep working.")

                Button {
                    objectName: "friendsRetry"
                    iconName: "rotate-cw"
                    text: qsTr("Try again")
                    onClicked: Friends.reconnect()
                }
            }
            FriendsBegin {
                id: begin
                objectName: "friendsBegin"
                visible: !page.hasFriends && !Friends.loading && !Friends.unreached
                width: parent.width
                height: implicitHeight
                leadHeight: page.leadHeight
                portal: page.portal
                onAddRequested: addPopup.open()
                onLinkRequested: {
                    player.copy(PeopleLinks.profileAddress(People.myId, People.myName, People.myNumber))
                    App.toast("success", qsTr("Copied the link to your profile"), qsTr("People who open it have to sign in, and only see what your profile shows them."))
                }
            }

            // From here on it is not about the one who is picked.
            Item {
                visible: lead.visible
                width: parent.width
                height: 17
                Rectangle {
                    y: 8
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }
            Column {
                id: shared
                objectName: "sharedWithFriends"
                width: parent.width
                spacing: 12

                // Worlds that go on whoever is there.
                Item {
                    visible: SharedWorlds.ids.length > 0
                    width: parent.width
                    // Air above a heading, none where it starts the column.
                    height: (y > 16 ? 22 : 0) + 28

                    SectionHeading {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        title: qsTr("Shared worlds")
                        count: SharedWorlds.ids.length
                    }
                }
                Flow {
                    readonly property real tile: shared.width >= 660 ? Math.floor((shared.width - 14) / 2) : shared.width
                    visible: SharedWorlds.ids.length > 0
                    width: parent.width
                    spacing: 14

                    Repeater {
                        model: SharedWorlds.ids

                        SharedWorldCard {
                            required property string modelData
                            width: parent.tile
                            worldId: modelData
                        }
                    }
                }

                // Those that ended, for as long as they can still be had back.
                Item {
                    visible: ended.count > 0
                    width: parent.width
                    height: (y > 16 ? 22 : 0) + 28

                    SectionHeading {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        title: qsTr("No longer shared")
                        count: ended.count
                    }
                }
                Column {
                    objectName: "endedWorlds"
                    visible: ended.count > 0
                    width: parent.width

                    Repeater {
                        id: ended
                        readonly property var all: SharedWorlds.drive.resting || []
                        // By number, so a row stays the same one while its progress moves.
                        model: all.length

                        EndedWorldRow {
                            required property int index
                            width: parent.width
                            last: index === ended.count - 1
                            world: ended.all[index] || ({})
                            onDeleteAsked: ShareFlow.actOnWorld(world.id, "restDelete")
                            onStopAsked: ShareFlow.actOnWorld(world.id, "restStop")
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: (y > 16 ? 22 : 0) + 28

                    Label {
                        id: shareWord
                        visible: false
                        text: qsTr("Share an instance")
                        role: "strong"
                        font.weight: Font.Medium
                    }
                    SectionHeading {
                        id: packsHeading
                        anchors.bottom: parent.bottom
                        width: parent.width
                        title: qsTr("Shared packs")
                        count: Sharing.packs.length

                        Button {
                            objectName: "shareInstanceButton"
                            // The name of the part comes first: with no room for both, the button is its icon.
                            readonly property bool roomy: packsHeading.nameWidth + 16 + 23 + 13 + shareWord.implicitWidth <= packsHeading.width
                            visible: Sharing.packs.length > 0
                            variant: roomy ? "ghost" : "secondary"
                            iconName: "plus"
                            text: roomy ? shareWord.text : ""
                            tip: roomy ? "" : shareWord.text
                            onClicked: ShareFlow.share(null)
                        }
                    }
                }

                // A link a friend sent over chat comes in here and lands at the top, with the other invites.
                InviteLinkField {
                    id: inviteLink
                    width: shared.width
                    onOpenRequested: id => page.navigate("instance", { id: id })
                    onFound: packId => {
                        page.foundPack = packId
                        list.positionViewAtBeginning()
                    }
                }

                Flow {
                    readonly property real tile: shared.width >= 660 ? Math.floor((shared.width - 14) / 2) : shared.width
                    visible: Sharing.packs.length > 0
                    width: parent.width
                    spacing: 14

                    Repeater {
                        model: Sharing.packs

                        SharedPackCard {
                            required property var modelData
                            width: parent.tile
                            pack: modelData
                            primary: false
                            onOpenRequested: id => page.navigate("instance", { id: id })
                        }
                    }
                }

                // The note that says which pack an instance belongs to cannot be read. It still plays.
                Repeater {
                    model: Sharing.damaged

                    Rectangle {
                        id: damaged

                        required property var modelData

                        objectName: "packDamaged-" + modelData.instanceId
                        width: shared.width
                        height: damagedColumn.height + 28
                        radius: Theme.radiusLg
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.line

                        Column {
                            id: damagedColumn
                            x: 14
                            y: 14
                            width: parent.width - 28
                            spacing: 10

                            Label {
                                width: parent.width
                                text: damaged.modelData.name
                                role: "strong"
                            }
                            Label {
                                width: parent.width
                                text: qsTr("The file that links this instance to its shared pack is damaged, so it gets no updates. The instance and your worlds are fine. Unlink the pack to share it again, or to join again with a new invite.")
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.3
                            }
                            Button {
                                size: "sm"
                                text: qsTr("Unlink the pack")
                                onClicked: Sharing.forget(damaged.modelData.instanceId)
                            }
                        }
                    }
                }

                // Nothing shared: the heading above already names the place, so it says what sharing does
                // and offers it. A picture and a second title here made the rail a stack of posters under a list of people.
                Rectangle {
                    objectName: "nothingShared"
                    visible: Sharing.packs.length === 0
                    width: parent.width
                    height: emptyColumn.height
                    color: "transparent"

                    Column {
                        id: emptyColumn
                        width: parent.width
                        spacing: 14

                        Label {
                            width: parent.width
                            text: Library.count > 0 ? qsTr("Share an instance and friends get the same mods you have. When you change something, they get the update.")
                                                    : qsTr("Once you have an instance, share it here and friends get the same mods you have.")
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.3
                        }
                        Button {
                            objectName: "shareFirstButton"
                            visible: Library.count > 0
                            variant: "secondary"
                            size: "sm"
                            iconName: "send"
                            text: qsTr("Share an instance")
                            onClicked: ShareFlow.share(null)
                        }
                    }
                }

            }
        }
    }

    // Signed out
    EmptyState {
        id: signedOut
        visible: !Friends.signedIn
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 60
        width: parent.width
        iconName: "users"
        art: true
        title: !page.portal ? qsTr("Not signed in to Modrinth")
             : Together.state === "noAccount" ? qsTr("Add your Minecraft account")
             : Together.state === "connecting" ? qsTr("Signing in to Portal")
             : Together.state === "failed" && Together.outdated ? qsTr("Update Portal")
             : Together.state === "failed" && Together.accountStale ? qsTr("Sign in to Minecraft again")
             : Together.state === "failed" && Together.downForAll === "portal" ? qsTr("Portal's friends are down for everyone")
             : Together.state === "failed" && Together.downForAll === "minecraft" ? qsTr("Minecraft's sign-in is down for everyone")
             : Together.state === "failed" ? qsTr("Portal could not sign you in")
             : !Together.introduced ? qsTr("Play with friends on Portal")
             : qsTr("Your Portal account is switched off")
        detail: !page.portal ? (Friends.signingIn ? qsTr("Finish signing in in your browser. Modrinth’s page says Modrinth App where it means Portal, so if it waits there, press its button and let the browser open Portal.")
                                                  : qsTr("Friends and shared packs use a Modrinth account. Friends on the Modrinth App can join your packs too."))
              : Together.state === "noAccount" ? qsTr("Friends on Portal use their Minecraft names. Sign in with Microsoft and your Portal account is set up automatically.")
              : Together.state === "connecting" ? qsTr("Confirming that this Minecraft account is yours. Your Microsoft sign-in stays on this PC.")
              : Together.state === "failed" && Together.accountStale ? qsTr("Your Minecraft sign-in expired. Sign in again to see your friends.")
              // Down for everyone, not only here (the status page says so): nothing on this PC needs fixing.
              : Together.state === "failed" && Together.downForAll === "portal" ? qsTr("Portal's servers are down, so it isn't your PC or your connection. Your friends come back when the servers do, and your games keep working.")
              : Together.state === "failed" && Together.downForAll === "minecraft" ? qsTr("Microsoft's sign-in is down, so Portal can't sign you in yet. Nothing on this PC needs fixing, and Portal keeps trying.")
              : Together.state === "failed" ? (Together.problem.length > 0 ? Together.problem : qsTr("Check your connection, then try again."))
              : !Together.introduced ? qsTr("Add friends by their Minecraft names, see what they play and join each other's worlds. Switching it on sends your Minecraft name and ID to Portal's service, and saves your personal launcher settings there for your other PCs. Your Microsoft sign-in stays on this PC. Nothing is sent until you switch it on.")
              : qsTr("You need it for friends, joining each other's worlds and syncing to your other PCs. Switch it on to sign in with your Minecraft account.")

        Button {
            objectName: "portalSignIn"
            // While it signs in, the words say so beside a spinner instead of an empty button.
            visible: page.portal && Together.state !== "connecting"
            variant: "primary"
            size: "lg"
            // Down for everyone: trying again here can't help, and the status page says when it is back.
            readonly property bool downForAll: Together.state === "failed" && Together.downForAll.length > 0
            iconName: Together.state === "noAccount" ? "user-plus" : Together.outdated ? "download" : Together.accountStale ? "log-in" : downForAll ? "activity" : Together.state === "failed" ? "rotate-cw"
                    : Together.state === "connecting" ? "" : "power"
            text: Together.state === "noAccount" ? qsTr("Add an account") : Together.outdated ? qsTr("Check for updates") : Together.accountStale ? qsTr("Sign in again")
                : downForAll ? qsTr("See Portal's status")
                : Together.state === "failed" ? qsTr("Try again")
                : Together.state === "connecting" ? qsTr("Signing in") : qsTr("Turn on")
            onClicked: {
                if (Together.outdated)
                    Settings.checkForUpdates()
                else if (Together.accountStale)
                    page.navigate("signInAgain", {})
                else if (Together.state === "noAccount")
                    page.navigate("settings", { section: "accounts" })
                else if (downForAll)
                    App.openExternal("https://portallauncher.com/status")
                else if (Together.state === "failed")
                    Together.retry()
                else
                    Together.enabled = true
            }
        }
        Row {
            objectName: "portalSigningIn"
            visible: page.portal && Together.state === "connecting"
            height: Theme.controlHeight
            spacing: 10

            Spinner {
                size: 16
                running: parent.visible
                calm: true
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("Signing in")
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Button {
            objectName: "portalDetails"
            visible: page.portal && Together.state === "off" && !Together.introduced
            size: "lg"
            text: qsTr("What Portal keeps")
            onClicked: page.navigate("settings", { section: "portal" })
        }
        ModrinthLinkButton {
            visible: !page.portal && Friends.signingIn
            size: "lg"
            copyLink: () => Friends.copyModrinthLink()
        }
        Button {
            objectName: "modrinthSignIn"
            visible: !page.portal
            variant: Friends.signingIn ? "secondary" : "primary"
            size: "lg"
            iconName: Friends.signingIn ? "" : "log-in"
            text: Friends.signingIn ? qsTr("Cancel") : qsTr("Sign in with Modrinth")
            onClicked: Friends.signingIn ? Friends.cancelSignIn() : Friends.signIn()
        }
    }

    // A friend's profile, over everything above. Made when it opens and gone when it closes,
    // figure and all, so a closed profile costs nothing.
    Loader {
        id: profileLoader
        objectName: "friendProfile"
        anchors.fill: parent
        z: 20
        active: page.profileId.length > 0 && Friends.signedIn
        sourceComponent: FriendProfile {
            userId: page.profileId
            byKey: page.profileByKey
            onCloseRequested: page.closeProfile()
            onStepRequested: delta => page.stepProfile(delta)
            onNavigate: (name, args) => page.navigate(name, args)
            onInviteRequested: (friend, anchor) => {
                inviteMenu.friend = friend
                inviteMenu.popup(anchor, 0, anchor.height + 4)
            }
            onRemoveRequested: friend => {
                removeDialog.friend = friend
                removeDialog.open()
            }
            onLinkRequested: friend => {
                minecraftDialog.friendId = friend.userId
                minecraftDialog.playerName = ""
                minecraftDialog.playerUuid = ""
                minecraftName.text = friend.minecraftName || ""
                minecraftDialog.open()
            }
            onBellRequested: (friend, on) => page.setBell(friend, on)
            onNotesRequested: friend => notesDialog.edit(friend)
            onBlockRequested: friend => {
                blockDialog.friend = friend
                blockDialog.open()
            }
        }
    }
}
