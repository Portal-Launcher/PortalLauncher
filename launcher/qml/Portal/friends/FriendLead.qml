import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "Social.js" as Social

// The friend who is picked: the pack they are in fills the picture, and they stand in it with whoever plays along.
// Pointing at Join, or being on it with the keys, shows what it does: you step in beside them, in what you wear in
// that pack. When they are not in a game they stand in one of Portal's own places.
Item {
    id: lead

    property var person: null          // as Friends.byId gives them
    property var player: null          // their PlayerProfile
    property var met: null             // the last time you were in a game together: { instance, last }
    property bool portal: false

    signal profileRequested()
    signal inviteRequested(Item anchor)
    signal menuRequested(Item anchor)
    signal findRequested()

    readonly property string userId: person ? person.userId : ""
    readonly property string name: !person ? "" : person.gone ? qsTr("Deleted account") : person.nick || person.name
    readonly property bool playing: person !== null && person.presence === "playing"
    readonly property var instance: playing && person.instanceId.length > 0 && Library.revision >= 0 ? Library.byId(person.instanceId) : null
    readonly property var invite: playing && person.inviteId.length > 0 && Friends.invites.length >= 0 ? Friends.inviteById(person.inviteId) : null
    readonly property string world: playing ? person.world || "" : ""
    readonly property bool canJoin: playing && ((world.length > 0 && Together.canJoinWorlds) || instance !== null || invite !== null)
    readonly property string publicPack: playing ? person.publicPack || "" : ""
    readonly property string artId: playing ? person.artId || "" : ""
    // For the picture only: your own copy of the same game, else the one from the page of the pack, else a place.
    readonly property var pictured: instance !== null ? instance : artId.length > 0 && Library.revision >= 0 ? Library.byId(artId) : null
    readonly property var known: pictured === null && publicPack.length > 0 && Discover.revision >= 0 ? Discover.packNamed(publicPack) : null
    readonly property var stand: ({ instanceId: !playing ? userId : publicPack.length > 0 ? publicPack : person.playing, name: playing ? person.playing : "", posterMark: "",
                                    cover: known !== null && known.cover ? String(known.cover) : "", coverColor: Theme.obsidian })

    readonly property string detail: {
        if (!playing)
            return ""
        const said = []
        if (person.server)
            said.push(person.server)
        else if (person.detail)
            said.push(person.detail)
        if (instance !== null || invite !== null || !canJoin)
            said.push(instance !== null ? qsTr("You have this pack") : invite !== null ? qsTr("You were invited") : qsTr("You don't have this pack"))
        return said.join(" · ")
    }
    readonly property string line: !person || person.gone ? ""
        : playing ? (world === "open" ? (instance !== null ? qsTr("Their world is open to friends") : qsTr("Their world is open. If you need their mods, Portal offers to install them."))
                    : world === "ask" ? (instance !== null ? qsTr("In their own world. You can ask to join.") : qsTr("You can ask to join. If you need their mods, Portal offers to install them.")) : "")
        : met && met.instance ? qsTr("You last played %1 together.").arg(met.instance) : ""

    // ---- Who stands in the picture

    // Whoever is in the same game: the same instance, invite or server, or the same pack by its name.
    readonly property var others: {
        if (!playing || !person.playing)
            return []
        return Friends.all.filter(f => f.userId !== userId && f.presence === "playing" && f.playing === person.playing && f.server === person.server && String(f.minecraftUuid || "").length > 0)
    }
    readonly property real tall: Math.round(height * 0.77)
    readonly property bool stepping: canJoin && mineFile.toString().length > 0 && (join.hovered || join.visualFocus || (Pad.active && join.activeFocus) || join.working || join.running)
    readonly property real wordsEnd: 28 + 268
    readonly property int pals: canJoin && width - 0.275 * tall - 0.83 * tall - 0.25 * tall < wordsEnd ? 0 : width < 560 ? 0 : Math.min(1, others.length)
    readonly property real friendAt: width - (pals > 0 ? 0.72 : 0.44) * tall
    // Off the buttons where the picture is narrow: closer to the friend then.
    readonly property real mineAt: Math.max(friendAt - 0.43 * tall, Math.min(friendAt - 0.32 * tall, 28 + ways.width + 10 + 0.27 * tall))
    // The words end where whoever may stand furthest left begins.
    readonly property real wordsRoom: Math.max(200, (canJoin ? mineAt : friendAt) - 0.27 * tall - 28 - 8)

    // What you would be wearing: the outfit tied to that pack if there is one, else what you wear now.
    readonly property var outfit: instance !== null && Wardrobe.outfits.length > 0 ? Wardrobe.outfitForInstance(instance.instanceId) : null
    readonly property var outfitSkin: outfit && Wardrobe.skins.length > 0 ? Wardrobe.skinById(outfit.skinId) : null
    readonly property url mineFile: outfitSkin ? outfitSkin.file : Wardrobe.current.file
    readonly property bool mineSlim: outfitSkin ? outfit.slim === true : Wardrobe.current.slim === true
    readonly property var mineCape: Wardrobe.capes.length > 0 ? Wardrobe.capeById(outfitSkin ? outfit.capeId : Wardrobe.current.capeId) : null

    readonly property Item firstButton: join.visible ? join : find.visible ? find : inviteButton.visible ? inviteButton : more
    function focusFirst() {
        firstButton.forceActiveFocus(Qt.TabFocusReason)
    }
    // For scripted runs.
    function probe() {
        return { userId: userId, name: name, playing: playing, canJoin: canJoin, stepping: stepping, pals: pals, figure: them.status, mine: String(mineFile), title: title.text, line: line, detail: detail,
                 wordsRoom: Math.round(wordsRoom), titleLines: title.lineCount, titleCut: title.truncated }
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: playing ? qsTr("%1 is playing %2").arg(name).arg(person.playing) : name

    InstanceArt {
        id: art
        anchors.fill: parent
        radius: Theme.radiusLg
        decodeSize: Qt.size(1600, 900)
        layout: "banner"
        instance: lead.pictured !== null ? lead.pictured : lead.stand
    }
    // The words stand down the left side, so that is where any picture gets dark.
    Rectangle {
        id: shade
        readonly property real reach: Math.max(0.3, Math.min(0.72, (28 + Math.max(words.widest, ways.width)) / Math.max(1, width)))
        anchors.fill: art
        radius: art.radius
        border.width: 1
        border.color: Theme.onArtRim
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.86) }
            GradientStop { position: shade.reach * 0.8; color: Theme.alpha(Theme.obsidian, 0.62) }
            GradientStop { position: Math.min(1, shade.reach + 0.2); color: Theme.alpha(Theme.obsidian, 0) }
        }
    }

    // Someone who plays along, a little further back.
    Repeater {
        model: lead.others.slice(0, lead.pals)

        Item {
            id: pal
            required property var modelData
            readonly property real tall: Math.round(lead.tall * 0.88)
            property var skin: ({})
            Binding {
                target: pal
                property: "skin"
                when: pal.visible
                value: Busts.revision >= 0 ? Busts.player(pal.modelData.minecraftUuid) : ({})
                restoreMode: Binding.RestoreNone
            }
            width: Math.round(tall * 0.8)
            height: tall
            x: Math.round(lead.width - 0.275 * lead.tall - width / 2)
            y: lead.height - height - Math.round(lead.height * 0.055)

            StillFigure {
                anchors.fill: parent
                visible: (pal.skin.file || "").toString().length > 0
                file: pal.skin.file || ""
                slim: pal.skin.slim === true
                yaw: -30
                pitch: 4
            }
        }
    }

    // Nobody knows their skin: their picture instead, or their letter.
    FriendAvatar {
        visible: lead.person !== null && !them.visible && String(lead.person.minecraftUuid || "").length === 0
        size: Math.round(lead.tall * 0.5)
        x: Math.round(lead.friendAt - width / 2)
        y: Math.round((lead.height - height) / 2)
        name: lead.name
        image: lead.person ? String(lead.person.avatar) : ""
    }
    SkinView {
        id: them
        objectName: "leadFigure"
        readonly property var worn: lead.person && Busts.revision >= 0 && String(lead.person.minecraftUuid || "").length > 0 ? Busts.player(lead.person.minecraftUuid) : ({})
        visible: (worn.file || "").toString().length > 0
        width: Math.round(lead.tall * 0.86)
        height: lead.tall
        x: Math.round(lead.friendAt - width / 2)
        y: lead.height - height - Math.round(lead.height * 0.02)
        source: worn.file || ""
        slim: worn.slim === true
        capeSource: lead.player && lead.player.cape.file ? lead.player.cape.file : ""
        pose: "idle"
        interactive: false
        turntable: false
        lookEnabled: false
        restAfter: 2500
        paused: Theme.reduceMotion || !lead.visible || !Window.active
        floor: false
        shadow: true
        yaw: -18
        pitch: 4
        homeYaw: -18
        homePitch: 4
        placeholderColor: Theme.mix(Theme.inkPale, Theme.obsidian, 0.6)
        fadeDuration: Theme.reduceMotion ? 0 : 260

        Behavior on x {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
        }
    }
    // They turn to you as you come.
    onSteppingChanged: {
        them.turnTo(stepping ? -34 : -18, 4)
        if (stepping)
            stroll.restart()
    }
    // You walk up and then stand there: nothing keeps moving for as long as the pointer rests or the game runs.
    Timer {
        id: stroll
        interval: 3500
    }

    // You, made once there is somebody to join and drawn only while you stand there.
    Loader {
        id: mine
        property real come: lead.stepping ? 1 : 0
        Behavior on come {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: 260; easing.type: Easing.OutCubic }
        }
        active: lead.canJoin && lead.mineFile.toString().length > 0
        visible: come > 0
        opacity: come
        width: Math.round(lead.tall * 0.82)
        height: Math.round(lead.tall * 0.95)
        x: Math.round(lead.mineAt - width / 2 - (1 - come) * 34)
        y: lead.height - height - Math.round(lead.height * 0.01)
        sourceComponent: SkinView {
            objectName: "leadYou"
            source: lead.mineFile
            slim: lead.mineSlim
            capeSource: lead.mineCape && lead.mineCape.file ? lead.mineCape.file : ""
            pose: "walk"
            interactive: false
            turntable: false
            lookEnabled: false
            attended: stroll.running
            restAfter: 1200
            paused: Theme.reduceMotion || !lead.stepping || !Window.active
            floor: false
            shadow: true
            steady: true
            yaw: 32
            pitch: 4
            homeYaw: 32
            homePitch: 4
            fadeDuration: 0
        }
    }

    // ---- The words

    TextMetrics {
        id: titleSize
        font.family: title.font.family
        font.weight: title.font.weight
        font.letterSpacing: title.font.letterSpacing
        font.capitalization: title.font.capitalization
        font.pixelSize: title.size
        text: title.text
    }
    Column {
        id: words
        readonly property real widest: Math.max(now.visible ? now.contentWidth : 0, title.contentWidth, about.visible ? about.contentWidth : 0, why.visible ? why.contentWidth : 0)
        x: 28
        y: lead.height - 26 - height
        width: lead.wordsRoom
        spacing: 0

        Label {
            id: now
            visible: text.length > 0
            width: parent.width
            text: !lead.person || lead.person.gone ? "" : lead.playing ? qsTr("%1 is playing").arg(lead.name) + (lead.person.since > 0 && Friends.capabilities.presenceSince ? " · " + Social.duration(lead.person.since) : "")
                : lead.person.presence === "online" ? (lead.person.idle ? qsTr("Away") : qsTr("In Portal"))
                : lead.person.lastSeen > 0 ? qsTr("Last online %1").arg(Social.ago(lead.person.lastSeen)) : qsTr("Offline")
            role: "strong"
            color: Theme.onArt
            bottomPadding: 2
        }
        Label {
            id: title
            width: parent.width
            text: lead.playing ? lead.person.playing : lead.name
            role: "display"
            // On one line where it fits, a little smaller if need be; else smaller still, on two.
            readonly property int size: lead.height < 360 ? 30 : lead.playing ? 36 : 42
            readonly property real fit: titleSize.advanceWidth > 0 ? (width - 2) / titleSize.advanceWidth : 1
            font.pixelSize: fit >= 1 ? size : fit >= 0.72 ? Math.floor(size * fit) : Math.max(22, Math.floor(size * 0.72))
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            color: Theme.onArt
            bottomPadding: 5
        }
        Label {
            id: about
            visible: text.length > 0
            width: parent.width
            text: lead.detail
            color: Theme.onArtMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.25
        }
        Label {
            id: why
            visible: text.length > 0
            width: parent.width
            text: lead.line
            color: Theme.onArtMuted
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            lineHeight: 1.25
        }
        Item {
            width: 1
            height: 18
        }
        Row {
            id: ways
            spacing: 8

            JoinButton {
                id: join
                visible: lead.canJoin
                objectName: "join-" + lead.userId
                large: true
                height: profileButton.height
                primary: true
                instance: lead.instance
                invite: lead.invite
                friendName: lead.name
                packName: lead.playing ? lead.person.playing : ""
                server: lead.playing ? lead.person.server : ""
                world: Together.canJoinWorlds ? lead.world : ""
                friendId: lead.userId
                onClicked: Friends.join(lead.userId)
            }
            Button {
                id: find
                objectName: "leadFind"
                visible: lead.playing && !lead.canJoin
                size: "lg"
                variant: "primary"
                iconName: lead.publicPack.length > 0 ? "download" : "search"
                text: lead.publicPack.length > 0 ? qsTr("Get this pack") : qsTr("Find this pack")
                tip: !lead.playing ? "" : lead.publicPack.length > 0 ? qsTr("Opens %1 in Discover, at the version they play").arg(lead.known ? lead.known.title : lead.person.playing)
                                                                     : qsTr("Search Discover for %1").arg(lead.person.playing)
                onClicked: lead.findRequested()
            }
            Button {
                id: inviteButton
                objectName: "leadInvite"
                visible: lead.person !== null && !lead.playing && !lead.person.gone
                size: "lg"
                variant: "primary"
                iconName: "send"
                text: qsTr("Invite to a pack")
                onClicked: lead.inviteRequested(inviteButton)
            }
            Button {
                id: profileButton
                objectName: "leadProfile"
                visible: lead.person !== null && !lead.person.gone
                size: "lg"
                onArt: true
                text: qsTr("Profile")
                onClicked: lead.profileRequested()
            }
            Button {
                id: more
                objectName: "leadMore"
                size: "lg"
                onArt: true
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: lead.menuRequested(more)
            }
        }
    }
}
