import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social

// One friend, opened from their row or card: their Minecraft figure on the
// wardrobe's stage, what Portal knows about them and where it comes from, the
// names, skins and capes it has seen them in, and what you can do from here.
// It lies over the list and takes the keyboard; Esc goes back to the row.
FocusScope {
    id: profile

    property string userId
    // Opened from the keyboard: the first control shows its ring.
    property bool byKey: false

    signal closeRequested()
    signal stepRequested(int delta)
    signal navigate(string page, var args)
    signal inviteRequested(var friend, Item anchor)
    signal removeRequested(var friend)
    signal linkRequested(var friend)
    signal blockRequested(var friend)
    signal bellRequested(var friend, bool on)
    signal notesRequested(var friend)

    readonly property int gutter: 28
    // The friend as the list has them now; null once they are off it. Read through `all` so it follows changes.
    readonly property var live: {
        const list = Friends.all
        return list.length >= 0 ? Friends.byId(profile.userId) : null
    }
    // What was last known, so a friend removed while this is open still has a face and a name.
    property var held: ({})
    onLiveChanged: if (live) held = live
    readonly property var who: live ? live : held
    readonly property bool onList: live !== null
    readonly property bool gone: who.gone === true
    // Whose friend this is: Portal's own list, or the Modrinth one of a launcher without a Portal account.
    readonly property bool onPortal: Friends.source === "portal"
    // You have a world open and they are around to come: the likelier wish than a pack.
    readonly property bool canInviteToWorld: onPortal && Together.hosting && onList && !gone && (who.presence || "offline") !== "offline"
    readonly property string uuid: who.minecraftUuid || ""
    readonly property bool linked: uuid.length > 0
    readonly property string modrinthName: gone ? qsTr("Deleted account") : (who.name || "")
    readonly property string minecraftName: player.name.length > 0 ? player.name : (who.minecraftName || "")
    readonly property string title: linked && minecraftName.length > 0 ? minecraftName : modrinthName
    readonly property var shared: Sharing.packs.filter(p => p.ownerId === profile.userId || p.members.some(m => m.userId === profile.userId))
    readonly property var met: player.met
    readonly property bool joinable: live !== null && Friends.canJoin(live)
    readonly property int place: Friends.all.findIndex(f => f.userId === profile.userId)
    // The skin the stage shows: one picked from the history, else what they wear now.
    readonly property var shownSkin: preview ? preview : (player.wearing.file ? player.wearing : null)

    property var preview: null
    property var previewCape: null
    property bool wide: false
    property real reveal: 0

    function backToNow() {
        preview = null
        previewCape = null
    }

    function saveSkin() {
        const skin = profile.shownSkin
        if (!skin)
            return
        const name = profile.minecraftName.length > 0 ? profile.minecraftName : profile.modrinthName
        const saved = Wardrobe.addFromFile(skin.file, name)
        // The wardrobe says itself why a file could not go in.
        if (!saved)
            return
        Wardrobe.setArmStyle(saved.id, skin.slim === true)
        App.toast("success", qsTr("Saved %1's skin to your wardrobe").arg(name),
                  qsTr("It is called %1 there, so it stays clear whose design it is.").arg(saved.name || name))
    }

    // LB and RB: the friend before or after, as [ and ] and the arrows at the top do.
    function padShoulder(step) {
        if (Friends.all.length < 2 || profile.place < 0)
            return false
        profile.stepRequested(step)
        return true
    }

    // For scripted runs: what the profile shows.
    function probe() {
        return {
            userId: profile.userId, title: profile.title, linked: profile.linked, onList: profile.onList, gone: profile.gone,
            status: player.status, known: player.known, names: player.names.map(n => n.name), skins: player.skins.length,
            capes: player.capes.length, logState: player.logState, preview: profile.preview ? profile.preview.key : "",
            wide: profile.wide, copied: player.lastCopied(), watching: player.watching
        }
    }

    Component.onCompleted: {
        if (live)
            held = live
        reveal = 1
        if (byKey)
            back.forceActiveFocus(Qt.TabFocusReason)
        else
            profile.forceActiveFocus()
    }
    // A different friend (Previous, Next) starts with what they wear now.
    onUserIdChanged: {
        backToNow()
        held = Friends.byId(userId) || ({})
        side.contentY = 0
    }

    Behavior on reveal {
        enabled: !Theme.reduceMotion
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
    opacity: reveal
    transform: Translate { x: (1 - profile.reveal) * 18 }

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Profile of %1").arg(profile.title)

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape) {
            if (profile.preview || profile.previewCape)
                profile.backToNow()
            else if (profile.wide)
                profile.wide = false
            else
                profile.closeRequested()
        } else if (event.key === Qt.Key_BracketLeft) {
            profile.stepRequested(-1)
        } else if (event.key === Qt.Key_BracketRight) {
            profile.stepRequested(1)
        } else {
            return
        }
        event.accepted = true
    }

    PlayerProfile {
        id: player
        uuid: profile.uuid
        // Only while somebody can see it: not behind another page, not with the window put away.
        watching: profile.visible && profile.Window.visibility !== Window.Minimized && profile.Window.visibility !== Window.Hidden
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }
    // The list underneath gets nothing through the profile.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    // ---- Top bar ------------------------------------------------------------------------------

    Item {
        id: bar
        width: parent.width
        height: 64

        Button {
            id: back
            objectName: "profileBack"
            x: profile.gutter - 10
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            iconName: "arrow-left"
            text: qsTr("Friends")
            tip: qsTr("Back to the list")
            onClicked: profile.closeRequested()
        }

        Row {
            anchors.right: parent.right
            anchors.rightMargin: profile.gutter - 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            visible: Friends.all.length > 1 && profile.place >= 0

            Label {
                anchors.verticalCenter: parent.verticalCenter
                rightPadding: 10
                text: qsTr("%1 of %2").arg(profile.place + 1).arg(Friends.all.length)
                role: "meta"
                color: Theme.textDim
            }
            IconButton {
                objectName: "profilePrevious"
                iconName: "chevron-left"
                tip: qsTr("Previous friend")
                shortcut: "["
                onClicked: profile.stepRequested(-1)
            }
            IconButton {
                objectName: "profileNext"
                iconName: "chevron-right"
                tip: qsTr("Next friend")
                shortcut: "]"
                onClicked: profile.stepRequested(1)
            }
        }
    }

    // ---- The figure ---------------------------------------------------------------------------

    readonly property real stageWidth: wide ? width - gutter * 2 : Math.round(Math.max(300, Math.min(640, (width - gutter * 2) * 0.42)))

    ProfileFigure {
        id: figure
        x: profile.gutter
        y: bar.height
        width: profile.stageWidth
        height: profile.height - y - profile.gutter
        person: profile.who
        player: player
        preview: profile.preview
        previewCape: profile.previewCape
        wide: profile.wide
        onWideRequested: on => profile.wide = on
        onBackToNow: profile.backToNow()

        Behavior on width {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    // ---- Everything else ----------------------------------------------------------------------

    Flickable {
        id: side
        objectName: "profileSide"
        x: profile.gutter + profile.stageWidth + 36
        y: bar.height
        width: Math.max(0, profile.width - x - profile.gutter + 14)
        height: profile.height - y
        contentHeight: body.height + 36
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        opacity: profile.wide ? 0 : 1
        visible: opacity > 0

        Behavior on opacity {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.fast }
        }

        SmoothWheel {
            flickable: side
        }
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: body
            width: side.width - 14
            spacing: 0

            // Who: a small line in the mono face, the name large in the display face, and what they are doing.
            Row {
                width: parent.width
                height: 26
                spacing: 8

                FriendAvatar {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 22
                    name: profile.modrinthName
                    image: profile.gone ? "" : String(profile.who.avatar || "")
                    presence: profile.onList ? (profile.who.presence || "") : ""
                    away: presence === "online" && profile.who.idle === true
                    ringColor: Theme.window
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - 30)
                    text: profile.onPortal ? (profile.gone ? qsTr("Account deleted") : qsTr("Friend on Portal"))
                        : profile.gone ? qsTr("Deleted Modrinth account")
                        : profile.linked ? qsTr("%1 on Modrinth").arg(profile.modrinthName) : qsTr("Friend on Modrinth")
                    role: "meta"
                    color: Theme.textMuted
                }
            }
            Label {
                id: heroName
                objectName: "profileName"
                width: parent.width
                height: 64
                text: profile.title
                role: "hero"
                // Sixteen wide letters still fit; a long Modrinth name steps down before it is cut.
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 30
                verticalAlignment: Text.AlignVCenter
                Accessible.name: profile.title
            }
            // What the player keeps about them. Theirs alone, so it is worded as theirs.
            Label {
                objectName: "profileNotes"
                readonly property var parts: (profile.who.nick ? [qsTr("You call them %1").arg(profile.who.nick)] : []).concat(profile.who.labels || [])
                visible: profile.onList && parts.length > 0
                width: parent.width
                // Clear of the big letters above, which reach below their line.
                height: visible ? 32 : 0
                verticalAlignment: Text.AlignBottom
                text: parts.join("  \u00b7  ")
                role: "body"
                color: Theme.textMuted
            }
            Row {
                width: parent.width
                height: 24
                spacing: 8
                visible: presenceWords.text.length > 0

                Rectangle {
                    visible: profile.onList && profile.who.presence !== "offline" && Friends.presenceKnown
                    width: 8
                    height: 8
                    radius: 4
                    color: Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: presenceWords
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - 16)
                    role: "body"
                    color: Theme.textMuted
                    text: {
                        if (!profile.onList)
                            return qsTr("Not on your friends list any more")
                        if (profile.gone)
                            return ""
                        const p = profile.who.presence
                        if (p === "playing")
                            return qsTr("In game, %1").arg(profile.who.playing)
                        if (p === "online")
                            return profile.who.idle === true ? qsTr("Away") : Friends.source === "portal" ? qsTr("Online, not playing") : qsTr("Online, not in a pack")
                        return Friends.presenceKnown ? qsTr("Offline") : ""
                    }
                }
            }

            Item { width: 1; height: 18 }

            // Nothing to do for someone who is off the list or whose account is gone; their notice says what is left.
            Flow {
                id: actions
                visible: profile.onList && !profile.gone
                width: parent.width
                spacing: 8

                JoinButton {
                    objectName: "profileJoin"
                    visible: profile.joinable
                    primary: true
                    instance: profile.live && profile.live.instanceId.length > 0 ? Library.byId(profile.live.instanceId) : null
                    invite: profile.live && profile.live.inviteId.length > 0 ? Friends.inviteById(profile.live.inviteId) : null
                    friendName: profile.modrinthName
                    packName: profile.live ? profile.live.playing : ""
                    server: profile.live ? profile.live.server : ""
                    world: profile.live ? (profile.live.world || "") : ""
                    friendId: profile.userId
                    onClicked: Friends.join(profile.userId)
                }
                Button {
                    objectName: "profileInviteToWorld"
                    visible: profile.canInviteToWorld
                    variant: profile.joinable ? "secondary" : "primary"
                    iconName: "door-open"
                    text: qsTr("Invite to your world")
                    onClicked: Together.inviteToWorld(profile.userId, profile.who.name)
                }
                Button {
                    id: inviteButton
                    objectName: "profileInvite"
                    // While you host, the world is the invite on show; the pack one waits under More.
                    visible: profile.onList && !profile.gone && !profile.canInviteToWorld
                    variant: profile.joinable ? "secondary" : "primary"
                    iconName: "send"
                    text: qsTr("Invite to a pack")
                    onClicked: profile.inviteRequested(profile.who, inviteButton)
                }
                Button {
                    objectName: "profileSaveSkin"
                    visible: profile.linked && profile.shownSkin !== null && profile.shownSkin.fallback !== true
                    iconName: "shirt"
                    text: profile.preview && !profile.preview.current ? qsTr("Save this skin") : qsTr("Save their skin")
                    tip: qsTr("Adds it to your wardrobe under %1's name").arg(profile.minecraftName)
                    onClicked: profile.saveSkin()
                }
                IconButton {
                    objectName: "profileFavorite"
                    iconName: "star"
                    active: profile.who.favorite === true
                    tip: profile.who.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
                    onClicked: Friends.notes.setFavorite(profile.userId, !profile.who.favorite)
                }
                IconButton {
                    objectName: "profileBell"
                    visible: profile.onPortal
                    iconName: "bell"
                    active: profile.who.bell === true
                    tip: profile.who.bell ? qsTr("Stop telling me about their world") : qsTr("Tell me when I can join their world")
                    onClicked: profile.bellRequested(profile.who, !profile.who.bell)
                }
                IconButton {
                    id: moreButton
                    objectName: "profileMore"
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: moreMenu.popup(moreButton, 0, moreButton.height + 6)
                }
            }

            Item { width: 1; height: actions.visible ? 22 : 4 }

            Column {
                id: notices
                width: parent.width
                spacing: 8
                bottomPadding: visibleChildren.length > 0 ? 22 : 0

                ProfileNotice {
                    objectName: "profileNoticeRemoved"
                    visible: !profile.onList
                    tone: "warning"
                    iconName: "user-x"
                    title: qsTr("%1 is not on your friends list any more").arg(profile.modrinthName)
                    detail: profile.onPortal ? qsTr("Removed from your friends. What Portal saw of their Minecraft player stays on this PC.")
                                             : qsTr("Removed here or on Modrinth. What Portal saw of their Minecraft player stays on this PC.")
                    actionText: qsTr("Back to friends")
                    onActed: profile.closeRequested()
                }
                ProfileNotice {
                    objectName: "profileNoticeGone"
                    visible: profile.onList && profile.gone
                    tone: "warning"
                    iconName: "ghost"
                    title: profile.onPortal ? qsTr("This Portal account was deleted") : qsTr("This Modrinth account was deleted")
                    detail: profile.onPortal ? qsTr("It stays on your list until you remove it. A request to their Minecraft name reaches them if they come back.")
                                             : qsTr("It stays on your list until you remove it. Nothing can reach them through Modrinth now.")
                    actionText: qsTr("Remove")
                    onActed: profile.removeRequested(profile.who)
                }
                ProfileNotice {
                    objectName: "profileNoticeOffline"
                    visible: profile.linked && player.status === "offline"
                    iconName: "wifi-off"
                    title: qsTr("Minecraft can't be reached right now")
                    detail: player.checkedAt > 0 ? qsTr("Showing what Portal saw %1.").arg(Social.ago(player.checkedAt))
                                                 : qsTr("Their figure and names show once it answers.")
                    actionText: qsTr("Try again")
                    actionName: "profileRetry"
                    onActed: player.checkNow()
                }
                ProfileNotice {
                    objectName: "profileNoticeLimited"
                    visible: profile.linked && player.status === "limited"
                    iconName: "hourglass"
                    title: qsTr("Minecraft asked Portal to slow down")
                    detail: player.retryAt > 0 ? qsTr("Portal looks again at %1. Nothing is lost meanwhile.").arg(Qt.formatTime(new Date(player.retryAt), "HH:mm"))
                                               : qsTr("Portal looks again in a moment.")
                }
                ProfileNotice {
                    objectName: "profileNoticeMissing"
                    visible: profile.linked && (player.status === "missing" || player.missing)
                    tone: "warning"
                    iconName: "user-x"
                    title: qsTr("Minecraft has no player with this UUID now")
                    detail: qsTr("Asked %1. The account may have been deleted. What Portal saw before stays here. If they play on another account, link that one.")
                            .arg(player.checkedAt > 0 ? Social.ago(player.checkedAt) : qsTr("just now"))
                    actionText: profile.onList ? qsTr("Change link") : ""
                    onActed: profile.linkRequested(profile.who)
                }
                ProfileNotice {
                    visible: profile.linked && player.status === "failed"
                    iconName: "circle-alert"
                    title: qsTr("Minecraft's answer could not be used")
                    detail: qsTr("Portal asks again in a few minutes.")
                    actionText: qsTr("Try again")
                    onActed: player.checkNow()
                }
                ProfileNotice {
                    objectName: "profileNoticeSetAside"
                    visible: profile.linked && player.logState === "setAside"
                    tone: "warning"
                    iconName: "file-warning"
                    title: qsTr("The record of players was damaged")
                    detail: qsTr("It could not be read, so it was set aside as %1 and a new one started. What Portal sees from now on is kept.")
                            .arg(player.setAside.split(/[\\/]/).pop())
                }
                ProfileNotice {
                    objectName: "profileNoticeNewer"
                    visible: profile.linked && player.logState === "newer"
                    iconName: "info"
                    title: qsTr("This record was written by a newer Portal")
                    detail: qsTr("It is shown as it is and left untouched. Nothing new is kept until this Portal is updated.")
                }
                ProfileNotice {
                    visible: profile.linked && player.logState === "unwritable"
                    tone: "danger"
                    iconName: "hard-drive"
                    title: qsTr("Portal could not save what it saw")
                    detail: qsTr("The record of players could not be written to the data folder. It tries again with the next change.")
                }
            }

            // What Portal knows, each with where it comes from.
            Grid {
                id: facts
                width: parent.width
                columns: 2
                columnSpacing: 24
                rowSpacing: 18

                readonly property real cell: (width - columnSpacing) / 2

                Fact {
                    label: qsTr("Friends since")
                    value: profile.who.friendSince > 0 ? Social.day(profile.who.friendSince) : qsTr("Not said")
                    detail: profile.onPortal ? (profile.who.friendSince > 0 ? qsTr("When you became friends on Portal") : qsTr("Portal did not say when"))
                          : profile.who.friendSince > 0 ? qsTr("When the request was sent, as Modrinth keeps it") : qsTr("Modrinth did not say when")
                }
                Fact {
                    visible: profile.linked
                    label: qsTr("Played together")
                    value: profile.met.length > 0 ? Social.ago(profile.met[0].last) : qsTr("Not yet")
                    detail: profile.met.length === 0 ? qsTr("Noted when they are in a game with you")
                          : profile.met.length === 1 ? qsTr("In %1").arg(profile.met[0].instance)
                          : qsTr("In %1. %2 times since %3").arg(profile.met[0].instance).arg(profile.met.length).arg(Social.day(profile.met[profile.met.length - 1].first))
                }
                Fact {
                    label: qsTr("Packs you share")
                    value: profile.shared.length === 0 ? qsTr("None yet") : String(profile.shared.length)
                    detail: profile.shared.length === 0 ? qsTr("Invite them to one of yours") : profile.shared.map(p => p.name).join(", ")
                }
                Fact {
                    visible: profile.linked
                    label: qsTr("First seen")
                    value: player.since > 0 ? Social.day(player.since) : qsTr("Today")
                    detail: player.checkedAt > 0 ? qsTr("By Portal or your games. Minecraft last asked %1").arg(Social.ago(player.checkedAt))
                                                 : qsTr("By Portal or your games. Minecraft not asked yet")
                }
                Fact {
                    visible: profile.linked
                    label: qsTr("Minecraft UUID")
                    value: Social.shortUuid(profile.uuid)
                    detail: qsTr("Stays the same through every name change")
                    copyText: player.dashedUuid
                    copyName: "profileCopyUuid"
                    onCopied: text => {
                        player.copy(text)
                        App.toast("success", qsTr("Copied the UUID"), text)
                    }
                }
            }

            Item { width: 1; height: 34 }

            ProfileHistory {
                visible: profile.linked
                width: parent.width
                player: player
                who: profile.minecraftName.length > 0 ? profile.minecraftName : qsTr("them")
                pickedSkin: profile.preview ? profile.preview.key : ""
                pickedCape: profile.previewCape ? profile.previewCape.key : ""
                onSkinPicked: skin => {
                    profile.preview = skin.current && !profile.previewCape ? null : skin
                }
                onCapePicked: cape => {
                    profile.previewCape = cape.current ? null : cape
                }
            }

            Item { width: 1; height: profile.linked ? 34 : 0 }

            // Packs you are both in.
            Item {
                width: parent.width
                height: 38

                Label {
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 10
                    text: qsTr("Packs you share")
                    role: "title"
                }
            }
            Repeater {
                model: profile.shared

                Item {
                    id: packRow
                    required property var modelData
                    readonly property var instance: modelData.instanceId.length > 0 ? Library.byId(modelData.instanceId) : null

                    width: body.width
                    height: 56
                    // A pack on this PC opens its instance, from the keyboard as from a click.
                    activeFocusOnTab: packRow.instance !== null

                    Accessible.role: packRow.instance !== null ? Accessible.Button : Accessible.StaticText
                    Accessible.name: packRow.modelData.name
                    Accessible.onPressAction: if (packRow.instance !== null) profile.navigate("instance", { id: packRow.modelData.instanceId })

                    Keys.onPressed: event => {
                        if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter && event.key !== Qt.Key_Space)
                            return
                        if (!event.isAutoRepeat && packRow.instance !== null)
                            profile.navigate("instance", { id: packRow.modelData.instanceId })
                        event.accepted = true
                    }

                    HoverHandler {
                        id: packHover
                        enabled: packRow.instance !== null
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        enabled: packRow.instance !== null
                        onTapped: profile.navigate("instance", { id: packRow.modelData.instanceId })
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: -8
                        anchors.rightMargin: -8
                        radius: Theme.radius
                        color: packHover.hovered ? Theme.raised : "transparent"

                        FocusRing {
                            visible: packRow.activeFocus
                        }
                    }
                    InstanceArt {
                        id: packArt
                        anchors.verticalCenter: parent.verticalCenter
                        width: packRow.instance ? 64 : 0
                        height: 36
                        visible: packRow.instance !== null
                        radius: Theme.radius
                        decodeSize: Qt.size(192, 108)
                        instance: packRow.instance
                    }
                    Column {
                        anchors.left: packArt.right
                        anchors.leftMargin: packRow.instance ? 14 : 0
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Label {
                            width: parent.width
                            text: packRow.modelData.name
                            role: "strong"
                        }
                        Label {
                            width: parent.width
                            text: packRow.modelData.role === "owner" ? qsTr("Yours. They are in it")
                                : packRow.modelData.ownerId === profile.userId ? qsTr("Theirs. You joined it")
                                : qsTr("You are both in it")
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
            }
            Label {
                visible: profile.shared.length === 0
                width: parent.width
                text: qsTr("No packs in common yet. Invite them to one you share and they get the same mods you have.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }

            Item { width: 1; height: 30 }

            Rectangle {
                width: parent.width
                height: 1
                color: Theme.line
            }
            Label {
                width: parent.width
                topPadding: 14
                text: profile.onPortal
                      ? qsTr("Where this comes from: their name, skin and cape from Mojang's own profile service, games together from your game's player list, what they play from Portal. Mojang keeps no record of old names or skins for anyone to look up, so the history is what Portal has seen, kept on this PC only.")
                      : profile.linked
                      ? qsTr("Where this comes from: their name, skin and cape from Mojang's own profile service, games together from your game's player list, the rest from Modrinth. Mojang keeps no record of old names or skins for anyone to look up, so the history is what Portal has seen, kept on this PC only.")
                      : qsTr("Where this comes from: Modrinth. Once a Minecraft player is linked, their name, skin and cape come from Mojang's own profile service, and Portal keeps what it sees on this PC only.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
    }

    Menu {
        id: moreMenu

        // When it opened, so how long ago Minecraft was asked is worked out then and not once for good.
        property double openedAt: 0

        MenuItem {
            visible: profile.linked && profile.minecraftName.length > 0
            height: visible ? implicitHeight : 0
            objectName: "profileCopyName"
            text: qsTr("Copy Minecraft name")
            iconName: "copy"
            onTriggered: {
                player.copy(profile.minecraftName)
                App.toast("success", qsTr("Copied %1").arg(profile.minecraftName), "")
            }
        }
        MenuItem {
            visible: profile.linked
            height: visible ? implicitHeight : 0
            text: qsTr("Copy Minecraft UUID")
            iconName: "fingerprint"
            onTriggered: {
                player.copy(player.dashedUuid)
                App.toast("success", qsTr("Copied the UUID"), player.dashedUuid)
            }
        }
        MenuItem {
            objectName: "profileNotesEdit"
            enabled: profile.onList
            text: qsTr("Name and labels...")
            iconName: "tag"
            onTriggered: profile.notesRequested(profile.who)
        }
        MenuItem {
            objectName: "profileRecheck"
            visible: profile.linked
            height: visible ? implicitHeight : 0
            // Mojang answers the same player about once a minute; sooner only repeats the last answer.
            enabled: player.status !== "asking" && player.status !== "queued" && moreMenu.openedAt - player.checkedAt > 60000
            text: qsTr("Ask Minecraft again")
            iconName: "refresh-cw"
            onTriggered: player.checkNow()
        }
        MenuItem {
            visible: !profile.gone && !profile.onPortal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Copy Modrinth name")
            iconName: "copy"
            onTriggered: {
                player.copy(profile.modrinthName)
                App.toast("success", qsTr("Copied %1").arg(profile.modrinthName), "")
            }
        }
        MenuSeparator {
            // A line only where something follows it: a friend on Portal has none of the Modrinth items.
            visible: !profile.onPortal || profile.canInviteToWorld
            height: visible ? implicitHeight : 0
        }
        MenuItem {
            objectName: "profileInviteToPack"
            visible: profile.canInviteToWorld
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Invite to a pack...")
            iconName: "send"
            onTriggered: profile.inviteRequested(profile.who, moreButton)
        }
        MenuItem {
            visible: !profile.gone && !profile.onPortal
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Open their Modrinth profile")
            iconName: "external-link"
            onTriggered: App.openExternal("https://modrinth.com/user/" + encodeURIComponent(profile.who.name))
        }
        MenuItem {
            // A friend on Portal is their Minecraft account: there is nothing to link.
            visible: !profile.onPortal
            height: visible ? implicitHeight : 0
            enabled: visible && profile.onList
            text: profile.linked ? qsTr("Link a different Minecraft account...") : qsTr("Link a Minecraft account")
            iconName: "link"
            onTriggered: profile.linked ? profile.linkRequested(profile.who) : figure.focusLink()
        }
        MenuItem {
            objectName: "profileUnlink"
            visible: profile.linked && !profile.onPortal
            height: visible ? implicitHeight : 0
            enabled: visible && profile.onList
            text: qsTr("Unlink Minecraft account")
            iconName: "unlink"
            onTriggered: Friends.unlinkMinecraft(profile.userId)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "profileBlock"
            visible: profile.onPortal && profile.onList
            height: visible ? implicitHeight : 0
            enabled: visible
            text: qsTr("Block...")
            iconName: "ban"
            destructive: true
            onTriggered: profile.blockRequested(profile.who)
        }
        MenuItem {
            objectName: "profileRemove"
            enabled: profile.onList
            text: qsTr("Remove friend...")
            iconName: "user-minus"
            destructive: true
            onTriggered: profile.removeRequested(profile.who)
        }
    }

    Connections {
        target: moreMenu
        function onAboutToShow() {
            moreMenu.openedAt = Date.now()
        }
    }

    component Fact: Column {
        id: fact

        property string label
        property string value
        property string detail
        property string copyText: ""
        property string copyName: ""

        signal copied(string text)

        width: (parent ? parent.width - 24 : 0) / 2
        spacing: 3

        Label {
            width: parent.width
            text: fact.label
            role: "meta"
            color: Theme.textDim
        }
        Row {
            width: parent.width
            spacing: 6

            Label {
                id: factValue
                width: Math.min(implicitWidth, parent.width - (copy.visible ? copy.width + 6 : 0))
                anchors.verticalCenter: parent.verticalCenter
                text: fact.value
                role: "title"
                tabular: true
            }
            IconButton {
                id: copy
                objectName: fact.copyName
                visible: fact.copyText.length > 0
                anchors.verticalCenter: parent.verticalCenter
                extent: 24
                iconSize: 13
                iconName: "copy"
                tip: qsTr("Copy")
                onClicked: fact.copied(fact.copyText)
            }
        }
        Label {
            width: parent.width
            text: fact.detail
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            maximumLineCount: 2
        }
    }
}
