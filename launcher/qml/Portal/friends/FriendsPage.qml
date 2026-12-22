import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// Friends on the left: requests first, then who is in game, online and
// offline. Packs on the right: invites first, then everything you share or
// joined. Friends go by Minecraft name through the Portal account; shared packs
// are kept on Modrinth and need a Modrinth session. Without the Portal service
// built in, both run on Modrinth as before.
Item {
    id: page

    signal navigate(string page, var args)

    readonly property int gutter: 28
    readonly property real usable: Math.max(200, width - gutter * 2)
    // On a wide window the packs column grows a little and the list stops growing:
    // a friend's name and their Join should stay within one glance of each other.
    readonly property real railBase: Math.round(Math.max(288, Math.min(400, usable * 0.36)))
    readonly property real listWidth: Math.min(usable - railBase - 28, 940)
    readonly property real railWidth: Math.min(600, usable - listWidth - 28)
    // Where the right column starts, and where the page's content ends.
    readonly property real railX: gutter + listWidth + 28
    readonly property real contentRight: railX + railWidth
    readonly property bool hasFriends: Friends.count > 0
    // True while the list is driven from the keyboard; shows the focus ring.
    property bool keyNav: false
    property int recentRows: 2

    // One violet action on the page, the one that matters most right now: join
    // the friend worth joining, answer a pack invite, send or apply an update,
    // accept a friend request, then share or add. Everything else is quiet.
    // Friends through the Portal account, by Minecraft name. Otherwise through Modrinth.
    // Portal's own friends, and every state on the way to them: where this build has the Portal account,
    // nobody without friends on screen is sent to Modrinth for them.
    readonly property bool portal: Friends.source === "portal" || (Together.available && !Friends.signedIn)
    readonly property string joinId: Social.bestJoin(Friends.all, f => Library.byId(f.instanceId))
    readonly property string primaryKey: {
        if (!Friends.signedIn)
            return ""
        if (joinId.length > 0)
            return "join:" + joinId
        const invite = Friends.invites.find(v => v.state !== "installing")
        if (invite)
            return "invite:" + invite.inviteId
        const pack = Sharing.packs.find(p => p.role === "owner" ? p.changeCount > 0 : p.updateAvailable)
        if (pack)
            return "pack:" + pack.packId
        if (Friends.requests.length > 0)
            return "request:" + Friends.requests[0].userId
        return hasFriends && Sharing.packs.length === 0 && Library.count > 0 ? "share" : "add"
    }
    readonly property string requestPrimary: primaryKey.startsWith("request:") ? primaryKey.substring(8) : ""
    // How many different packs there are a Join for, so a card can say why its Join is the violet one.
    readonly property int joinableCount: {
        const seen = {}
        for (const f of Friends.all) {
            if (f.presence !== "playing")
                continue
            if (f.instanceId.length > 0 && Library.byId(f.instanceId))
                seen["i:" + f.instanceId] = true
            else if (f.inviteId.length > 0)
                seen["v:" + f.inviteId] = true
        }
        return Object.keys(seen).length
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

    // Back to the list, with the keyboard on the friend whose profile it was when it came from there.
    // The page was asked for again while it shows: the list, not a profile.
    function showTop() {
        if (profileId.length > 0)
            closeProfile()
    }

    function closeProfile() {
        const id = profileId
        const byKey = profileByKey
        profileId = ""
        Qt.callLater(() => {
            if (byKey) {
                page.landOn(id, true)
            } else {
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

    function inRow(r, userId) {
        return r.kind === "friend" ? r.userId === userId : r.kind === "session" && r.members.some(m => m.userId === userId)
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
            if (page.hasFriends)
                addPopup.open()
            else
                lonelyForm.focusField()
        } else if (a.invite === true) {
            inviteLink.focusField()
        } else if (a.profile !== undefined) {
            openProfile(String(a.profile), false)
        } else if (a.userId !== undefined) {
            landOn(String(a.userId), true)
        }
    }

    // Puts the keyboard on a friend's row and brings it into view. A friend in a
    // folded group is found by unfolding the groups once.
    function landOn(userId, unfold) {
        for (let i = 0; i < view.rows.count; i++) {
            const r = view.rows.get(i)
            if (page.inRow(r, userId)) {
                list.currentIndex = i
                list.positionViewAtIndex(i, ListView.Contain)
                page.keyNav = true
                list.forceActiveFocus()
                return
            }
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

    onVisibleChanged: {
        ShareFlow.friendsVisible = visible
        Friends.pageShown = visible
    }
    Component.onCompleted: {
        ShareFlow.friendsVisible = visible
        Friends.pageShown = visible
        Qt.callLater(page.offerFriend)
    }

    readonly property bool canOffer: Friends.signedIn && ShareFlow.pendingFriend.length > 0
    onCanOfferChanged: if (canOffer) Qt.callLater(page.offerFriend)

    function offerFriend() {
        const name = ShareFlow.pendingFriend
        if (name.length === 0 || !Friends.signedIn)
            return
        ShareFlow.pendingFriend = ""
        if (page.hasFriends) {
            addPopup.open()
            addPopup.fill(name)
        } else {
            lonelyForm.fill(name)
        }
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
        const minecraft = { profiles: Friends.all.map(f => ({ userId: f.userId, name: f.minecraftName || "", uuid: f.minecraftUuid || "" })), recent: Friends.recentPlayers, matches: view.matchCount }
        const profile = profileLoader.item ? profileLoader.item.probe() : null
        if (!item)
            return { focus: "", minecraft: minecraft, profile: profile }
        const at = item.mapToItem(page, 0, 0)
        return {
            minecraft: minecraft,
            profile: profile,
            focus: item.objectName.length > 0 ? item.objectName : String(item.Accessible.name) + " " + String(item).split("(")[0],
            y: Math.round(at.y), h: Math.round(item.height), top: header.height, bottom: page.height,
            listY: Math.round(list.contentY), railY: Math.round(rail.contentY)
        }
    }

    function rowAt(index) {
        return index >= 0 && index < view.rows.count ? view.rows.get(index) : null
    }

    function showRowMenu(index, anchor, x, y) {
        const r = rowAt(index)
        if (!r || (r.kind !== "friend" && r.kind !== "session"))
            return
        showMenuFor(r.userId, anchor, x, y)
    }

    function showMenuFor(userId, anchor, x, y) {
        rowMenu.friend = Friends.byId(userId)
        rowMenu.popup(anchor, x, y)
    }

    // The pack itself when it is known, else whatever goes by that name.
    function find(title, publicPack) {
        if (publicPack && Together.openPack({ pack: publicPack }))
            return
        page.navigate("discover", { type: "modpack", query: title })
    }

    function showInviteMenu(index, anchor) {
        const r = rowAt(index)
        if (!r || (r.kind !== "friend" && r.kind !== "session"))
            return
        inviteMenu.friend = Friends.byId(r.userId)
        inviteMenu.popup(anchor, 0, anchor.height + 4)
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
        if (r.kind === "header") {
            view.setFolded(r.section, !r.folded)
            return
        }
        const f = Friends.byId(r.userId)
        if (r.kind === "friend")
            page.openProfile(r.userId, true)
        else if (Friends.canJoin(f))
            Friends.join(f.userId)
        else
            page.find(r.name, r.publicPack)
    }

    // J on a row: join what they are playing, when that can be done.
    function joinRow(index) {
        const r = rowAt(index)
        if (!r || (r.kind !== "friend" && r.kind !== "session"))
            return
        const f = Friends.byId(r.userId)
        if (Friends.canJoin(f))
            Friends.join(f.userId)
    }

    FriendsView {
        id: view
        search: search.text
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
            objectName: "friendFavorite"
            text: rowMenu.friend && rowMenu.friend.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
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
            App.toast("info", qsTr("You will hear when %1's world is open to you").arg(friend.name), qsTr("Not while you are in a game yourself."))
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
                readonly property bool joined: inviteMenu.friend !== null && modelData.members.some(m => m.userId === inviteMenu.friend.userId)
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
            list.forceActiveFocus()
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
            privateAsk.ask(pack, () => page.sendInvite(pack, friend))
    }

    function sendInvite(pack, friend) {
        Sharing.invite(pack, [friend.userId])
        App.toast("success", qsTr("Invited %1 to %2").arg(friend.name).arg(pack.name),
                  page.portal ? qsTr("It shows in their Portal, and waits there if they are away.") : qsTr("They get a notification on Modrinth."))
    }

    SharePrivateAsk {
        id: privateAsk
    }

    Dialog {
        id: removeDialog

        property var friend: null

        title: friend ? qsTr("Remove %1 from your friends?").arg(friend.name) : ""
        subtitle: qsTr("You stop seeing each other online. Packs you share with them stay shared. Undo on the message takes it back; after that, adding them again sends a request they have to accept.")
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
        subtitle: qsTr("They come off your friends list and can no longer send you requests, see when you are online or ask to join your world. They are not told. You can undo it in Settings, under Account.")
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

    // Header
    Item {
        id: header
        width: parent.width
        height: Friends.signedIn && page.hasFriends ? (labels.visible ? 176 : 138) : 84
        z: 2
        visible: !page.covered

        Rectangle {
            anchors.fill: parent
            color: Theme.window
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: Friends.signedIn && ((list.visible && !list.atYBeginning) || !rail.atYBeginning) ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }

        Label {
            id: title
            x: page.gutter
            y: 26
            text: qsTr("Friends")
            role: "display"
        }
        Label {
            id: counts
            anchors.left: title.right
            anchors.leftMargin: 14
            anchors.baseline: title.baseline
            // Drops out rather than being cut when the buttons need the room.
            visible: Friends.signedIn && page.hasFriends && x + implicitWidth + 16 <= accountButton.x
            // Without the presence socket nobody can be counted as online or not.
            // The count only: the In game and Online sections below each carry their own.
            text: Format.count(Friends.count, qsTr("1 friend"), qsTr("%1 friends"))
            role: "meta"
            color: Theme.textDim
        }

        // Who you are on Modrinth, in the page's top corner where the packs
        // column ends. Adding people belongs to the list, beside its filter.
        Button {
            id: accountButton
            objectName: "modrinthAccount"
            // The least used control on the page: Tab reaches it last, after both columns.
            readonly property bool keysAfterPage: true
            readonly property int keysAfterPageOrder: 1
            visible: Friends.signedIn
            x: page.contentRight - width
            y: 28
            variant: "ghost"
            text: page.portal ? Together.name : Friends.me.name
            trailingIconName: "chevron-down"
            tip: page.portal ? qsTr("Your Portal account") : qsTr("Your Modrinth account")
            leftPadding: 40
            rightPadding: 12
            onClicked: accountMenu.popup(accountButton, accountButton.width - accountMenu.width, accountButton.height + 6)

            FriendAvatar {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                size: 22
                name: page.portal ? Together.name : (Friends.me.name || "")
                image: !page.portal && Friends.me.avatar ? String(Friends.me.avatar) : ""
                minecraftUuid: page.portal ? Together.uuid : ""
                bust: page.portal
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
                    objectName: "accountFollows"
                    visible: page.portal
                    enabled: visible
                    text: qsTr("Who you follow")
                    iconName: "users"
                    onTriggered: followsDialog.open()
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
            }
        }

        // Ends where every row action in the list ends, level with the filter.
        Button {
            id: addButton
            objectName: "addFriendButton"
            visible: Friends.signedIn && page.hasFriends
            x: page.gutter + page.listWidth - width
            anchors.verticalCenter: search.verticalCenter
            variant: page.primaryKey === "add" && page.hasFriends && !addPopup.opened ? "primary" : "secondary"
            iconName: "user-plus"
            text: qsTr("Add friend")
            onClicked: addPopup.opened ? addPopup.close() : addPopup.open()

            AddFriendPopup {
                id: addPopup
                x: addButton.width - width
                y: addButton.height + 8
            }
        }

        SearchField {
            id: search
            objectName: "friendSearch"
            // Nobody to filter yet, so the field stays out of the empty page.
            visible: Friends.signedIn && page.hasFriends
            x: page.gutter
            y: 86
            width: Math.min(280, page.listWidth)
            placeholderText: qsTr("Filter friends")
            Keys.onDownPressed: {
                list.forceActiveFocus()
                list.currentIndex = Math.min(1, list.count - 1)
            }
        }
    }

    // Under the filter once there is something to choose from: favourites and the player's own labels. One line that
    // is walked sideways, so many labels never push the list down.
    ListView {
        id: labels
        objectName: "friendLabels"
        readonly property var names: (Friends.notes.favorites > 0 ? ["*"] : []).concat(Friends.notes.labels)
        // The label that was chosen is gone from everybody: back to everybody, not to an empty list.
        onNamesChanged: if (view.label.length > 0 && !names.includes(view.label)) view.label = ""

        visible: Friends.signedIn && page.hasFriends && names.length > 0 && !page.covered
        x: page.gutter
        y: 128
        z: 3
        width: page.listWidth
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
            text: modelData === "*" ? qsTr("Favourites") : modelData
            checked: view.label === modelData
            onActiveFocusChanged: if (activeFocus) labels.positionViewAtIndex(labels.names.indexOf(modelData), ListView.Contain)
            onClicked: {
                view.label = view.label === modelData ? "" : modelData
                checked = Qt.binding(() => view.label === modelData)
            }
        }
    }

    // Left column: people
    ListView {
        id: list
        objectName: "friendsList"
        visible: Friends.signedIn && page.hasFriends && !page.covered
        x: page.gutter - 10
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.listWidth + 20
        clip: true
        topMargin: 2
        bottomMargin: 28
        model: view.rows
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        focus: true
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false

        onActiveFocusChanged: if (activeFocus) page.keyNav = true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Friends")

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

        // True when the keyboard is on `item` or inside it.
        function holds(item, focused) {
            for (let p = focused; p; p = p.parent) {
                if (p === item)
                    return true
            }
            return false
        }

        // Right goes from a row onto its own buttons (Join, Invite, a face on a card), Left and Right
        // walk them, Left from the first and Up or Down come back to the rows. The last one's Right
        // is not taken, so the keyboard goes on to the packs beside the list. A controller's arrows
        // go to the button alone, so the buttons call this themselves (keyList on the row).
        function walkStops(event) {
            const focused = list.Window.activeFocusItem
            const row = list.itemAtIndex(list.currentIndex)
            const stops = row ? row.padStops() : []
            const at = stops.findIndex(s => list.holds(s, focused))
            if (event.key === Qt.Key_Left) {
                if (at > 0)
                    stops[at - 1].forceActiveFocus(Qt.TabFocusReason)
                else
                    list.forceActiveFocus()
                event.accepted = true
            } else if (event.key === Qt.Key_Right) {
                if (at >= 0 && at < stops.length - 1) {
                    stops[at + 1].forceActiveFocus(Qt.TabFocusReason)
                    event.accepted = true
                }
            } else if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
                list.forceActiveFocus()
                list.rowKey(event)
            }
        }

        Keys.onPressed: event => {
            const focused = list.Window.activeFocusItem
            if (focused && focused !== list) {
                // Enter, Space and the letters belong to the button that has the keyboard; the menu
                // key it did not take is the row's.
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down)
                    list.walkStops(event)
                else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)))
                    list.rowKey(event)
                return
            }
            list.rowKey(event)
        }

        function rowKey(event) {
            const last = list.count - 1
            page.keyNav = true
            if (event.key === Qt.Key_Right) {
                const row = list.itemAtIndex(list.currentIndex)
                const stops = row ? row.padStops() : []
                if (stops.length > 0) {
                    stops[0].forceActiveFocus(Qt.TabFocusReason)
                    event.accepted = true
                }
                return
            }
            if (event.key === Qt.Key_Down) {
                list.currentIndex = Math.min(last, list.currentIndex + 1)
            } else if (event.key === Qt.Key_Up) {
                if (list.currentIndex <= 0) {
                    search.forceActiveFocus()
                    event.accepted = true
                    return
                }
                list.currentIndex = list.currentIndex - 1
            } else if (event.key === Qt.Key_Home) {
                list.currentIndex = 0
            } else if (event.key === Qt.Key_End) {
                list.currentIndex = last
            } else if (event.key === Qt.Key_PageDown) {
                list.currentIndex = Math.min(last, list.currentIndex + 8)
            } else if (event.key === Qt.Key_PageUp) {
                list.currentIndex = Math.max(0, list.currentIndex - 8)
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                page.activate(list.currentIndex)
            } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                page.showRowMenu(list.currentIndex, list.itemAtIndex(list.currentIndex), list.width - 230, 50)
            } else if (event.key === Qt.Key_Delete) {
                page.askRemove(list.currentIndex)
            } else if (event.key === Qt.Key_J) {
                page.joinRow(list.currentIndex)
            } else if (event.key === Qt.Key_I) {
                const item = list.itemAtIndex(list.currentIndex)
                if (item)
                    page.showInviteMenu(list.currentIndex, item)
            } else {
                return
            }
            list.positionViewAtIndex(list.currentIndex, ListView.Contain)
            event.accepted = true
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
            required property string server
            required property int since
            required property double lastSeen
            required property double flashAt
            required property var members
            required property string world
            required property string detail
            required property string artId
            required property string publicPack
            required property bool idle
            required property bool gone
            required property string nick
            required property bool favorite
            required property bool bell

            readonly property bool current: ListView.isCurrentItem && list.activeFocus && page.keyNav

            function padStops() {
                const item = friendSlot.item || sessionSlot.item
                return item ? item.padStops() : []
            }
            // The keyboard came onto a button in this row from somewhere else: the row is the current one.
            function entered() {
                list.currentIndex = slot.index
                page.keyNav = true
            }

            width: list.width
            height: kind === "header" ? 40 : kind === "session" ? 100 : 56

            ListView.onReused: opacity = 1

            Loader {
                active: slot.kind === "header"
                width: parent.width
                height: 40
                sourceComponent: FriendSectionHeader {
                    title: slot.name
                    count: slot.count
                    folded: slot.folded
                    current: slot.current
                    live: slot.section === "playing"
                    onToggled: {
                        list.currentIndex = slot.index
                        view.setFolded(slot.section, !slot.folded)
                    }
                }
            }
            Loader {
                id: sessionSlot
                active: slot.kind === "session"
                width: parent.width
                height: 100
                sourceComponent: SessionCard {
                    objectName: "session-" + slot.userId
                    title: slot.name
                    members: slot.members
                    instanceId: slot.instanceId
                    inviteId: slot.inviteId
                    server: slot.server
                    world: slot.world
                    detail: slot.detail
                    artId: slot.artId
                    publicPack: slot.publicPack
                    since: slot.since
                    flashAt: slot.flashAt
                    current: slot.current
                    primaryJoin: slot.members.some(m => page.primaryKey === "join:" + m.userId)
                    joinable: page.joinableCount
                    menuUserId: rowMenu.opened && rowMenu.friend !== null && slot.members.some(m => m.userId === rowMenu.friend.userId) ? rowMenu.friend.userId : ""
                    onPicked: {
                        list.currentIndex = slot.index
                        list.forceActiveFocus()
                        page.keyNav = false
                    }
                    onActivated: {
                        list.currentIndex = slot.index
                        page.activate(slot.index)
                    }
                    keyList: list
                    onFocusEntered: slot.entered()
                    onMemberMenuRequested: (userId, anchor, x, y) => page.showMenuFor(userId, anchor, x, y)
                    onMemberProfileRequested: userId => page.openProfile(userId, false)
                    onFindRequested: page.find(slot.name, slot.publicPack)
                }
            }
            Loader {
                id: friendSlot
                active: slot.kind === "friend"
                width: parent.width
                height: 56
                sourceComponent: FriendRow {
                    objectName: "friend-" + slot.userId
                    primaryJoin: page.primaryKey === "join:" + slot.userId
                    userId: slot.userId
                    name: slot.name
                    minecraftName: slot.minecraftName
                    minecraftUuid: slot.minecraftUuid
                    avatar: slot.avatar
                    presence: slot.presence
                    playing: slot.playing
                    instanceId: slot.instanceId
                    inviteId: slot.inviteId
                    server: slot.server
                    world: slot.world
                    detail: slot.detail
                    idle: slot.idle
                    gone: slot.gone
                    nick: slot.nick
                    favorite: slot.favorite
                    bell: slot.bell
                    since: slot.since
                    lastSeen: slot.lastSeen
                    flashAt: slot.flashAt
                    current: slot.current
                    menuOpen: (rowMenu.opened && rowMenu.friend !== null && rowMenu.friend.userId === slot.userId)
                              || (inviteMenu.opened && inviteMenu.friend !== null && inviteMenu.friend.userId === slot.userId)
                    onPicked: {
                        list.currentIndex = slot.index
                        list.forceActiveFocus()
                        page.keyNav = false
                    }
                    onActivated: {
                        list.currentIndex = slot.index
                        page.activate(slot.index)
                    }
                    keyList: list
                    onFocusEntered: slot.entered()
                    onMenuRequested: (anchor, x, y) => page.showRowMenu(slot.index, anchor, x, y)
                    onInviteRequested: anchor => page.showInviteMenu(slot.index, anchor)
                    onProfileRequested: page.openProfile(slot.userId, false)
                }
            }
        }
    }

    FollowsDialog {
        id: followsDialog
    }

    // Signed in, friends exist, but the filter matches nobody.
    EmptyState {
        visible: Friends.signedIn && page.hasFriends && view.matchCount === 0 && !page.covered
        x: page.gutter
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.listWidth
        quiet: true
        title: search.text.length === 0 ? qsTr("Nobody here right now") : view.label.length > 0 ? qsTr("Nobody here matches \"%1\"").arg(search.text) : qsTr("Nobody matches \"%1\"").arg(search.text)
        detail: view.label.length > 0 ? qsTr("Only part of your friends is shown.") : qsTr("Check the spelling, or search by the pack someone is playing.")

        Button {
            iconName: "x"
            text: qsTr("Show everybody")
            onClicked: {
                view.label = ""
                search.clear()
            }
        }
    }

    // The first list after signing in is on its way: the shape of a few rows, not "No friends yet",
    // which used to show for the second or two Modrinth took to answer.
    Column {
        id: waiting
        objectName: "friendsLoading"
        visible: Friends.signedIn && Friends.loading && !Friends.unreached && !page.hasFriends && !page.covered
        x: page.gutter - 10
        anchors.top: header.bottom
        anchors.topMargin: 16
        width: page.listWidth + 20

        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Loading your friends")

        Repeater {
            model: 6

            Item {
                required property int index

                width: waiting.width
                height: 56
                opacity: 1 - index * 0.14

                Skeleton {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: 36
                    height: 36
                    radius: Theme.radius
                }
                Skeleton {
                    x: 58
                    y: 14
                    width: 110 + (parent.index * 37) % 90
                    height: 11
                }
                Skeleton {
                    x: 58
                    y: 33
                    width: 64 + (parent.index * 53) % 60
                    height: 9
                }
            }
        }
    }

    // Signed in, and nobody could be asked who the friends are.
    EmptyState {
        objectName: "friendsUnreached"
        visible: Friends.signedIn && Friends.unreached && !page.hasFriends && !page.covered
        x: page.gutter
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.listWidth
        iconName: "cloud-off"
        title: qsTr("Portal can't be reached")
        detail: qsTr("It can be your connection, or Portal itself. Your friends are still your friends. They show up here by themselves as soon as it answers, and your games keep working.")

        Button {
            objectName: "friendsRetry"
            iconName: "rotate-cw"
            text: qsTr("Try again")
            onClicked: Friends.reconnect()
        }
    }

    // Signed in, no friends yet.
    Item {
        id: lonely
        visible: Friends.signedIn && !page.hasFriends && !Friends.loading && !Friends.unreached && !page.covered
        x: page.gutter - 10
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.listWidth + 20

        // The picture needs room; a short window gets the plain icon.
        EmptyState {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: parent.width
            art: height >= 430
            iconName: "user-plus"
            title: qsTr("No friends yet")
            detail: page.portal ? qsTr("Add someone by their Minecraft name. If they do not use Portal yet, your request waits for them. You will see when they are online and what they are playing.")
                                : qsTr("Add someone by their Modrinth username. You will see when they are online and what they are playing.")

            // Fixed height, so the answer line appearing does not move the page.
            Item {
                width: 380
                height: 84

                AddFriendForm {
                    id: lonelyForm
                    width: parent.width
                    primary: page.primaryKey === "add"
                }
            }
        }
    }

    // Right column: packs
    Flickable {
        id: rail
        objectName: "packRail"
        // Read column by column: the list first, then this column top to bottom.
        readonly property bool keysAfterPage: true
        visible: Friends.signedIn && !page.covered
        x: page.railX
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: page.railWidth + page.gutter
        contentHeight: railColumn.height + 28
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel {
            flickable: rail
        }

        ScrollGuard {
            flickable: rail
            snapRest: false
        }

        ScrollBar.vertical: ScrollBar {}

        Column {
            id: railColumn
            width: page.railWidth
            spacing: 10

            // A friend at the door, the way into a friend's world, invites, and your own world.
            TogetherPanel {
                objectName: "togetherPanel"
                width: railColumn.width
            }

            // A link a friend sent over chat comes in here and lands just below, with the other invites.
            InviteLinkField {
                id: inviteLink
                width: railColumn.width
                onOpenRequested: id => page.navigate("instance", { id: id })
                onFound: rail.contentY = 0
            }

            Repeater {
                model: Friends.invites

                PackInviteCard {
                    required property var modelData
                    width: railColumn.width
                    invite: modelData
                    primary: page.primaryKey === "invite:" + modelData.inviteId
                    onOpenRequested: id => page.navigate("instance", { id: id })
                }
            }

            FriendRequests {
                width: railColumn.width
                primaryId: page.requestPrimary
            }

            // Worlds that go on whoever is there.
            Item {
                visible: SharedWorlds.ids.length > 0
                width: parent.width
                height: 34

                Row {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 5
                    spacing: 8

                    Label {
                        text: qsTr("Worlds you keep going")
                        role: "title"
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: SharedWorlds.ids.length
                        role: "small"
                        tabular: true
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
            Repeater {
                model: SharedWorlds.ids

                SharedWorldCard {
                    required property string modelData
                    width: railColumn.width
                    worldId: modelData
                }
            }

            // Modrinth friends brought over who are not on Portal yet: here, so they are not simply gone. They
            // move into the list by themselves once they sign in to Portal with their Modrinth connected.
            Column {
                id: waitingRail
                objectName: "friendsFromModrinth"
                property bool all: false
                readonly property int shown: all ? Together.waitingFor.length : Math.min(5, Together.waitingFor.length)
                visible: page.portal && Together.waitingFor.length > 0
                width: railColumn.width
                spacing: 2

                Item {
                    width: parent.width
                    height: 34

                    Row {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 5
                        spacing: 8

                        Label {
                            text: qsTr("From Modrinth")
                            role: "title"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: Together.waitingFor.length
                            role: "small"
                            tabular: true
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                Label {
                    width: parent.width
                    text: qsTr("Not on Portal yet. They join your friends here by themselves when they sign in to Portal.")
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

            Item {
                width: parent.width
                height: 34

                Row {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 5
                    spacing: 8

                    Label {
                        text: qsTr("Shared packs")
                        role: "title"
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        visible: Sharing.packs.length > 0
                        text: Sharing.packs.length
                        role: "small"
                        tabular: true
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Button {
                    objectName: "shareInstanceButton"
                    visible: Sharing.packs.length > 0
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    size: "sm"
                    variant: "ghost"
                    iconName: "plus"
                    text: qsTr("Share an instance")
                    onClicked: ShareFlow.share(null)
                }
            }

            Repeater {
                model: Sharing.packs

                SharedPackCard {
                    required property var modelData
                    width: railColumn.width
                    pack: modelData
                    primary: page.primaryKey === "pack:" + modelData.packId
                    onOpenRequested: id => page.navigate("instance", { id: id })
                }
            }

            // The note that says which pack an instance belongs to cannot be read. It still plays.
            Repeater {
                model: Sharing.damaged

                Rectangle {
                    id: damaged

                    required property var modelData

                    objectName: "packDamaged-" + modelData.instanceId
                    width: railColumn.width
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
                            text: qsTr("The file that says which shared pack this is got damaged, so it gets no updates. The instance and your worlds are fine. Let go of the pack to share it again, or to join again with a new invite.")
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.3
                        }
                        Button {
                            size: "sm"
                            text: qsTr("Let go of the pack")
                            onClicked: Sharing.forget(damaged.modelData.instanceId)
                        }
                    }
                }
            }

            // Nothing shared: the heading above already names the place, so it says what sharing does
            // and offers it, in the outline a shared pack's card would take. A picture and a second
            // title here made the rail a stack of posters under a list of people.
            Rectangle {
                objectName: "nothingShared"
                visible: Sharing.packs.length === 0
                width: parent.width
                height: emptyColumn.height + 32
                radius: Theme.radiusLg
                color: "transparent"
                border.width: 1
                border.color: Theme.line

                Column {
                    id: emptyColumn
                    x: 16
                    y: 16
                    width: parent.width - 32
                    spacing: 12

                    Label {
                        width: parent.width
                        text: Library.count > 0 ? qsTr("Share an instance and friends get the same mods you have. When you change something, their copy follows.")
                                                : qsTr("Once you have an instance, share it here and friends get the same mods you have.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                    Button {
                        objectName: "shareFirstButton"
                        visible: Library.count > 0
                        variant: page.primaryKey === "share" ? "primary" : "secondary"
                        size: "sm"
                        iconName: "send"
                        text: qsTr("Share an instance")
                        onClicked: ShareFlow.share(null)
                    }
                }
            }

            // Minecraft players seen in your game, as a wall of figures. The section
            // only appears once there is somebody in it.
            Column {
                id: recent
                objectName: "recentPlayers"
                visible: Friends.recentPlayers.length > 0
                width: parent.width
                spacing: 4

                readonly property int columns: Math.max(3, Math.floor((width + 6) / 86))
                readonly property real tileWidth: Math.floor((width - (columns - 1) * 6) / columns)

                Item {
                    width: parent.width
                    height: 40

                    Row {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 5
                        spacing: 8

                        Label {
                            text: qsTr("Played with recently")
                            role: "title"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: Friends.recentPlayers.length
                            role: "small"
                            tabular: true
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                Grid {
                    columns: recent.columns
                    columnSpacing: 6
                    rowSpacing: 6

                    Repeater {
                        model: Friends.recentPlayers.slice(0, recent.columns * page.recentRows)

                        RecentPlayerTile {
                            required property var modelData
                            objectName: "recent-player-" + modelData.uuid
                            width: recent.tileWidth
                            id: met
                            player: modelData
                            onMenuRequested: (x, y) => {
                                playerMenu.player = modelData
                                playerMenu.popup(met, x, y)
                            }
                            onActivated: {
                                // Someone already linked opens their friend's profile; anyone else is offered to a friend.
                                if (modelData.friendId && Friends.byId(modelData.friendId)) {
                                    page.openProfile(modelData.friendId, false)
                                    return
                                }
                                // On Portal a player is their Minecraft name: a friend already, or one to ask.
                                if (page.portal) {
                                    const known = Friends.all.find(f => f.minecraftUuid === modelData.uuid || f.name.toLowerCase() === modelData.name.toLowerCase())
                                    if (known) {
                                        page.openProfile(known.userId, false)
                                    } else {
                                        addPopup.open()
                                        addPopup.fill(modelData.name, modelData.uuid || "")
                                    }
                                    return
                                }
                                minecraftDialog.friendId = modelData.friendId
                                minecraftDialog.playerName = modelData.name
                                minecraftDialog.playerUuid = modelData.uuid
                                minecraftDialog.open()
                            }
                        }
                    }
                }
                Button {
                    visible: Friends.recentPlayers.length > recent.columns * page.recentRows
                    text: qsTr("Show more players")
                    variant: "ghost"
                    size: "sm"
                    onClicked: page.recentRows += 3
                }
            }

            // Until then, one quiet line says what will come here.
            Row {
                visible: Friends.recentPlayers.length === 0
                topPadding: 8
                spacing: 8

                Icon {
                    name: "gamepad-2"
                    size: 14
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: railColumn.width - 22
                    text: qsTr("Players you meet in your game show up here.")
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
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
        detail: !page.portal ? (Friends.signingIn ? qsTr("Waiting for you to finish signing in. Your browser opened a Modrinth page.")
                                                  : qsTr("Friends and shared packs use a Modrinth account. Friends on the Modrinth App can join your packs too."))
              : Together.state === "noAccount" ? qsTr("Friends on Portal go by their Minecraft names. Sign in with Microsoft and yours is set up by itself: no second account, no password.")
              : Together.state === "connecting" ? qsTr("Showing Portal that this Minecraft account is yours. Your Microsoft sign-in stays on this PC.")
              : Together.state === "failed" && Together.accountStale ? qsTr("Your Minecraft sign-in ran out. Portal uses it to know who you are, so friends come back as soon as you are signed in.")
              // Down for everyone, not only here (the status page says so): nothing on this PC needs fixing.
              : Together.state === "failed" && Together.downForAll === "portal" ? qsTr("It isn't your PC or your connection: Portal's own service isn't answering anyone right now. Friends come back by themselves as soon as it does, and your games keep working.")
              : Together.state === "failed" && Together.downForAll === "minecraft" ? qsTr("Microsoft's sign-in isn't answering anyone right now, so Portal can't tell who you are yet. Nothing on this PC needs fixing, and Portal tries again by itself.")
              : Together.state === "failed" ? (Together.problem.length > 0 ? Together.problem : qsTr("Check your connection, then try again."))
              : !Together.introduced ? qsTr("Add friends by their Minecraft names, see what they play and join each other's worlds, with no second account. Switching it on sends your Minecraft name and ID to Portal's service, and keeps the launcher settings that are about you there for your next PC. Your Microsoft sign-in stays on this PC. Nothing is sent until you switch it on.")
              : qsTr("Friends, playing in each other's worlds, and what follows you to another PC all use it. Switch it on and you are signed in with your Minecraft account.")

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
                : Together.state === "connecting" ? qsTr("Signing in") : qsTr("Switch on")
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