import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "../friends"
import "../friends/Social.js" as Social

// Somebody's profile, or your own, laid over whatever page is open: who they are, what they have made of Minecraft and
// what the two of you have together. The service sends only what this player may see, so a part that is not here was not
// sent; the page never hides anything itself.
//
// Your own is the same page. Editing puts who sees each part beside that part and turns your line into a field; "See it
// as" asks the service what a friend or anybody else would get.
FocusScope {
    id: page

    property string personId
    property string personName

    signal closeRequested()
    signal navigate(string to, var args)

    readonly property int gutter: 28
    readonly property bool narrow: width < 640
    // To whole points of the screen: words that are drawn into a picture of their own first stay as sharp as they were.
    readonly property real dots: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    function snap(v) { return Math.round(v * dots) / dots }
    readonly property bool own: personId === People.myId
    property bool editing: false
    property string seenAs: "self"     // on your own page: self, friend or everyone

    // ---- What is known

    readonly property var mine: People.mine
    readonly property var answer: {
        if (People.revision < 0)
            return ({})
        if (!own)
            return People.person(personId)
        if (seenAs !== "self")
            return People.seenAs(seenAs)
        // Not asked yet, and nobody to ask.
        return mine.state || People.available ? mine : { state: "offline" }
    }
    readonly property var facts: answer.profile || ({})
    readonly property string state_: answer.state === "off" ? "offline" : answer.state || "loading"
    // Also when the account comes, or changes, while the page is open.
    readonly property bool wanting: own && People.available && !mine.state
    onWantingChanged: if (wanting) Qt.callLater(People.loadMine)
    readonly property bool shown: facts.shown === true
    readonly property bool loading: state_ === "loading" && !shown
    // The player turned it off. That is not a fault, and trying again would not help.
    readonly property bool off: state_ === "offline" && !Together.enabled
    readonly property bool unanswered: loading || state_ === "offline" || state_ === "failed"
    readonly property var friend: own ? null : Friends.all.length >= 0 ? Friends.byId(personId) : null
    readonly property bool isFriend: friend !== null
    readonly property bool blocked: !own && Together.blocked.some(b => (b.userId || b.id) === personId)
    readonly property bool asked: !own && Friends.outgoing.some(r => r.userId === personId)
    readonly property bool asks: !own && Friends.requests.some(r => r.userId === personId)
    readonly property string name: facts.name || (friend ? friend.name : "") || player.name || personName
    readonly property var badges: facts.badges || []
    readonly property var who: mine.who || ({})
    // The page by another name, for what is built later: there `page: page` would mean itself.
    readonly property var here: page
    // What most parts are set to.
    readonly property string usual: {
        const said = Object.values(who)
        const n = a => said.filter(s => s === a).length
        return n("everyone") > Math.max(n("friends"), n("nobody")) ? "everyone" : n("nobody") > n("friends") ? "nobody" : "friends"
    }
    readonly property bool stranger: !own && !isFriend || seenAs === "everyone"
    readonly property string comparing: People.compares.length >= 0 ? People.comparing(personId) : ""

    // Your own hours come from this PC's record, which knows the last hour played; everybody else gets the card.
    readonly property var record: own && seenAs === "self" && (People.life.total || 0) >= 3600 ? People.life : null
    readonly property var life: record ? { total: record.total, since: record.since, years: record.years, months: record.months } : facts.hours || null
    // The hours with a date and those from before, when there are both.
    readonly property var split: life ? PeopleWords.split(life, stranger) : null
    // Hours the player has to say something about, or worlds nobody has read: Statistics asks.
    readonly property bool moreHours: own && seenAs === "self" && !editing && ((People.life.perhaps || 0) > 0 || (People.life.doubts || []).length > 0 || (People.life.unnamed || 0) >= 3600)
    readonly property var traits: {
        const roads = {}
        return ((record && record.card && record.card.best) || facts.best || []).map(b => PeopleWords.trait(b.key, b.n, roads)).filter(t => t !== null).slice(0, 4)
    }
    readonly property var firsts: (record && record.card && record.card.firsts) || facts.firsts || []
    readonly property var packs: {
        const all = ((record && record.card && record.card.packs) || facts.packs || []).slice()
        const pinned = facts.pins ? facts.pins.pack : ""
        // Not by sort(): that may turn round what is equal, and the rest is in the order of its hours.
        return all.filter(pack => pack.key === pinned).concat(all.filter(pack => pack.key !== pinned))
    }
    readonly property var capes: {
        const all = (facts.capes || []).slice()
        const pinned = facts.pins ? facts.pins.cape : ""
        return all.filter(cape => cape.hash === pinned).concat(all.filter(cape => cape.hash !== pinned))
    }
    readonly property var names: facts.names || []
    readonly property var mutual: facts.friends || []
    readonly property var shared: isFriend ? Sharing.packs.filter(p => p.ownerId === personId || p.members.some(m => m.userId === personId)) : []
    // The two of you in a sentence or two: only what there is to say.
    readonly property string between: {
        if (!isFriend)
            return ""
        const said = []
        const from = facts.friendsSince || friend.friendSince || 0
        const met = player.met.length > 0 ? player.met[0] : null
        if (from > 0)
            said.push(qsTr("Friends since %1.").arg(PeopleWords.month(from)))
        if (met)
            said.push(met.instance ? qsTr("Last played together %1, in %2.").arg(PeopleWords.dayAgo(met.last)).arg(met.instance) : qsTr("Last played together %1.").arg(PeopleWords.dayAgo(met.last)))
        if (shared.length === 1)
            said.push(qsTr("You share %1.").arg(shared[0].name))
        else if (shared.length > 1)
            said.push(qsTr("You share %1 packs.").arg(shared.length))
        // One of them alone is a line, not a sentence.
        return said.length === 1 ? said[0].replace(/[.\u3002]$/, "") : said.join(" ")
    }
    readonly property bool bare: shown && !life && traits.length === 0 && firsts.length === 0 && packs.length === 0 && capes.length === 0

    // With nothing to read the player is the page: they come in from the side, and the few words stand beside them.
    readonly property bool alone: !narrow && !own && !loading && (!shown || bare && names.length < 2)

    // ---- The light of the page, out of the colours of their skin

    readonly property var ownSkin: {
        const skin = own && Busts.revision >= 0 ? Busts.account(personId) : null
        return skin && skin.file ? skin : null
    }
    readonly property var worn: ownSkin || player.wearing
    readonly property var light: page.worn.file && People.light ? People.light(page.worn.file) : ({})
    readonly property color keyLight: light.key ? light.key : Theme.accent
    readonly property color fillLight: light.fill ? light.fill : keyLight
    // As ink on the page: light enough to read in the dark look, deep enough in the light one.
    readonly property color tone: Theme.dark ? Theme.mix(keyLight, Theme.onArt, 0.12) : Theme.mix(keyLight, Theme.text, 0.42)

    property string capeOn: ""         // a cape of theirs picked from the row, on the figure
    property var skinOn: null

    function choose(part, audience) {
        People.change({ who: { [part]: audience } })
    }
    function askEveryone(parts, about) {
        const ask = everyoneAsk.build()
        ask.parts = parts
        ask.about = about
        ask.open()
    }
    function openPack(key) {
        const known = People.pack(key)
        if (known.state !== "ready")
            return
        page.navigate("discover", { projectId: key.startsWith("curseforge:") ? "cf:" + key.slice(11) : key.slice(9), type: "modpack" })
    }
    // Your own choices are here, as the account has them, and none is on its way.
    readonly property bool chosen: mine.state === "ready" && mine.saving !== true
    property double editedAt: 0
    property bool finishing: false     // Done was pressed while a choice was still being saved
    property bool toEdit: false        // came here to choose, and the choices are not in yet
    onChosenChanged: {
        if (!chosen)
            return
        if (toEdit)
            edit(true)
        else if (finishing)
            done()
    }
    // The one way of closing that is a yes: the choices are on the screen, the words beside them say what Done does, and
    // the account has every one of them. Leaving any other way says nothing about who may see it, so that stays asked.
    function done() {
        finishing = mine.state === "ready" && !chosen
        if (finishing)
            return
        if (chosen && People.life.tell === true)
            People.toldWhoSees()
        edit(false)
    }
    function edit(on) {
        toEdit = false
        finishing = false
        editing = on
        editedAt = Date.now()
        if (on) {
            seenAs = "self"
            Qt.callLater(() => { if (words.item) words.item.take() })
        }
    }

    // For scripted runs.
    function probe() {
        return { person: personId, name: name, state: state_, shown: shown, own: own, friend: isFriend, editing: editing, seenAs: seenAs,
                 badges: badges.map(b => b.id), traits: traits.length, packs: packs.length, capes: capes.length, names: names.length,
                 light: String(keyLight), narrow: narrow, compare: versusHost.item ? versusHost.item.probe() : null, height: Math.round(side.contentHeight) }
    }

    Connections {
        target: People
        // The choice did not get there: it is as it was, and the player sees that before anything is shown to anybody.
        function onRefused() { page.finishing = false }
    }

    onPersonIdChanged: {
        editing = false
        finishing = false
        toEdit = false
        seenAs = "self"
        capeOn = ""
        skinOn = null
        versus = false
        side.contentY = 0
        // As it is now, when it was looked at before.
        if (personId === People.myId && mine.state && mine.state !== "loading")
            People.loadMine()
    }
    Component.onCompleted: {
        page.forceActiveFocus()
        reveal = 1
    }
    // Opened: `byKey` shows where the keyboard is, `toCompare` came from somebody's question, `toEdit` from a page that
    // needs you to choose who sees what.
    function arrive(byKey, toCompare, choosing) {
        if (choosing && own && People.available) {
            if (chosen)
                Qt.callLater(() => page.edit(true))
            else
                toEdit = true
        }
        if (byKey)
            back.forceActiveFocus(Qt.TabFocusReason)
        if (toCompare && comparing.length > 0)
            Qt.callLater(compare)
    }

    property real reveal: 0
    Behavior on reveal {
        enabled: !Theme.reduceMotion
        NumberAnimation { duration: Theme.page; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }
    opacity: reveal

    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Profile of %1").arg(page.name)

    Keys.onEscapePressed: {
        if (page.capeOn.length > 0 || page.skinOn !== null) {
            page.capeOn = ""
            page.skinOn = null
        } else if (page.editing) {
            page.edit(false)
        } else {
            page.closeRequested()
        }
    }

    PlayerProfile {
        id: player
        uuid: page.personId
        watching: page.visible && page.Window.visibility !== Window.Minimized && page.Window.visibility !== Window.Hidden
    }

    Rectangle {
        anchors.fill: parent
        topLeftRadius: 14
        color: Theme.window
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        // The page it lies over is not pointed at either.
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
    }

    // ---- The figure, in their light. Behind everything: it has the whole height of the page and no frame.

    ProfileFigureLit {
        id: figure
        visible: !page.versus
        stand: page.narrow ? page.width : page.alone ? Math.round(page.width * 0.52) : Math.round(Math.max(250, Math.min(560, page.width * (page.width < 860 ? 0.36 : 0.4))))
        width: page.narrow ? page.width : Math.min(page.width, Math.round(stand * 1.9))
        height: page.narrow ? 300 : page.height
        y: page.narrow ? 40 - Math.min(side.contentY, 340) : 0
        opacity: page.narrow ? Math.max(0, 1 - side.contentY / 240) : 1
        player: player
        name: page.name
        keyLight: page.keyLight
        fillLight: page.fillLight
        skinOn: page.skinOn
        ownSkin: page.ownSkin
        capeFile: page.capeOn.length > 0 && People.revision >= 0 ? People.cape(page.capeOn)
                : page.facts.pins && page.facts.pins.cape && People.revision >= 0 ? People.cape(page.facts.pins.cape) : ""
        capePicked: page.capeOn.length > 0
        free: page.narrow
    }
    // A light this soft has fewer shades than it is wide, and shows them as rings. This breaks them up; it is too fine to see.
    ShaderEffect {
        anchors.fill: parent
        property real amount: Theme.dark ? 0.014 : 0.02
        property vector2d size: Qt.vector2d(width, height)
        fragmentShader: "../shaders/grain.frag.qsb"
    }

    // ---- Top bar

    Item {
        id: bar
        width: parent.width
        height: 60
        z: 3
        visible: !page.versus

        // In a narrow window the page goes on under it.
        Rectangle {
            width: parent.width
            height: parent.height + 28
            visible: opacity > 0
            opacity: page.narrow ? Math.max(0, Math.min(1, (side.contentY - 200) / 60)) : 0
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.window }
                GradientStop { position: 0.68; color: Theme.window }
                GradientStop { position: 1; color: Theme.alpha(Theme.window, 0) }
            }
        }

        Button {
            id: back
            objectName: "personBack"
            x: page.gutter - 12
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            iconName: "arrow-left"
            text: qsTr("Back")
            onClicked: page.closeRequested()
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: page.gutter - 4
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: seen.visible && !page.narrow
                text: qsTr("See it as")
                role: "small"
                color: Theme.textMuted
            }
            Segmented {
                id: seen
                objectName: "personSeenAs"
                visible: page.own && !page.editing && People.available
                value: page.seenAs
                options: [
                    { value: "self", label: qsTr("You") },
                    { value: "friend", label: qsTr("A friend") },
                    { value: "everyone", label: qsTr("Everyone") }
                ]
                onPicked: v => page.seenAs = v
            }
            Button {
                objectName: "personFollows"
                visible: page.own && !page.editing && page.seenAs === "self" && People.available && !page.narrow
                variant: "ghost"
                iconName: "users"
                text: qsTr("Followers")
                onClicked: {
                    followsLists.build().followers = true
                    followsLists.open()
                }
            }
            Button {
                objectName: "personEdit"
                visible: page.own && People.available
                enabled: page.editing ? !page.finishing : page.mine.state === "ready"
                variant: page.editing ? "primary" : "secondary"
                iconName: page.editing ? "check" : "pencil"
                text: page.finishing ? qsTr("Saving") : page.editing ? qsTr("Done") : qsTr("Edit")
                onClicked: {
                    if (!page.editing)
                        page.edit(true)
                    // The second half of a double click on Edit is not an answer.
                    else if (Date.now() - page.editedAt > 700)
                        page.done()
                }
            }
        }
    }

    // ---- Everything else

    Flickable {
        id: side
        objectName: "personSide"
        visible: !page.versus
        x: page.snap(page.narrow ? page.gutter : page.alone ? page.width * 0.5 : figure.stand + 12)
        y: page.narrow ? 0 : bar.height
        width: page.snap(Math.max(0, page.width - x - page.gutter + 14))
        height: page.snap(page.height - y)
        contentHeight: body.height + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        // Only once something has gone up under the bar.
        readonly property bool fades: !page.narrow && contentY > 0
        layer.enabled: fades
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: fade
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1
        }

        onHeightChanged: Qt.callLater(fill)
        // A short page does not end half way down: the years take the room there is.
        function fill() {
            const spare = page.narrow || page.editing || page.loading ? 0 : height - 48 - (body.height - lifeLine.barsHeight)
            lifeLine.barsHeight = Math.round(Math.max(112, Math.min(190, spare)))
        }

        SmoothWheel { flickable: side }
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: body
            width: Math.min(860, side.width - 14)
            spacing: 0
            transform: Translate { y: Theme.reduceMotion ? 0 : (1 - page.reveal) * 14 }
            onHeightChanged: Qt.callLater(side.fill)

            Item {
                width: 1
                height: page.narrow ? 330 : page.alone ? Math.max(40, Math.round(page.height * 0.3)) : Math.max(4, Math.min(56, page.height * 0.05))
            }

            // The name as large as the page has, the badges beside it as things.
            Item {
                id: hero
                readonly property real full: nameSize.advanceWidth(page.name.toUpperCase()) + page.name.length * 0.5 + 6
                // A name that would come out smaller than the numbers below it has the row for itself.
                readonly property bool under: badgeRow.width > 0 && full * 0.6 > width - badgeRow.width - 18
                width: parent.width
                height: under ? 88 + 70 : 88

                Label {
                    id: heroName
                    objectName: "personName"
                    // Its own width at full size, or what the badges leave of the row.
                    width: Math.min(hero.full, parent.width - (badgeRow.width > 0 && !hero.under ? badgeRow.width + 18 : 0))
                    height: 88
                    text: page.name
                    role: "hero"
                    font.pixelSize: 80
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 26
                    verticalAlignment: Text.AlignBottom
                    Accessible.role: Accessible.Heading
                }
                FontMetrics {
                    id: nameSize
                    font.family: Theme.fontDisplay
                    font.pixelSize: 80
                }
                BadgeShelf {
                    id: badgeRow
                    x: hero.under ? -4 : heroName.width + 18
                    // On the line the name stands on, whatever size the name came out at.
                    y: hero.under ? 94 : Math.round(heroName.baselineOffset) + 4 - height
                    badges: page.badges
                    size: 64
                    tone: page.keyLight
                    own: page.own && page.seenAs === "self"
                }
            }

            // Their own line, or the field it is written in.
            Loader {
                id: words
                width: parent.width
                sourceComponent: page.own && page.editing ? wordsField : (page.facts.words || "").length > 0 ? wordsLine : null
                active: true
                visible: item !== null
            }

            // What they do now, or how the two of you stand.
            Row {
                width: parent.width
                height: 30
                spacing: 8
                visible: standing.text.length > 0

                Label {
                    id: standing
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width)
                    color: page.friend !== null && page.friend.presence === "playing" ? Theme.text : Theme.textMuted
                    text: {
                        if (page.own)
                            return page.seenAs === "friend" ? qsTr("What a friend sees") : page.seenAs === "everyone" ? qsTr("What everyone on Portal sees") : ""
                        if (page.blocked)
                            return qsTr("You blocked them")
                        if (page.friend) {
                            const p = page.friend.presence
                            if (p === "playing")
                                return page.friend.playing.length > 0 ? qsTr("Playing %1").arg(page.friend.playing) : qsTr("In game")
                            if (p === "online")
                                return page.friend.idle === true ? qsTr("Away") : qsTr("Online")
                            return Friends.presenceKnown ? qsTr("Offline") : ""
                        }
                        if (page.asks)
                            return qsTr("They want to be friends")
                        return page.asked ? qsTr("You asked to be friends") : page.facts.follows === true ? qsTr("You follow them") : ""
                    }
                }
            }

            // Since when they play, and since when they are here.
            Label {
                readonly property var since: PeopleWords.joined(page.facts.minecraft || 0, page.facts.joined || 0)
                objectName: "personJoined"
                visible: text.length > 0 && !page.editing
                width: parent.width
                height: visible ? 26 : 0
                verticalAlignment: Text.AlignVCenter
                text: since.minecraft.length > 0 && since.portal.length > 0 ? qsTr("%1. %2").arg(since.minecraft).arg(since.portal) : since.minecraft || since.portal
                color: Theme.textMuted
            }

            Item { width: 1; height: actions.visible ? 12 : 0 }

            Flow {
                id: actions
                visible: !page.own && People.available
                width: parent.width
                spacing: 8

                JoinButton {
                    objectName: "personJoin"
                    height: Theme.controlHeight
                    visible: page.friend !== null && Friends.canJoin(page.friend)
                    primary: true
                    instance: page.friend && page.friend.instanceId.length > 0 ? Library.byId(page.friend.instanceId) : null
                    invite: page.friend && page.friend.inviteId.length > 0 ? Friends.inviteById(page.friend.inviteId) : null
                    friendName: page.name
                    packName: page.friend ? page.friend.playing : ""
                    server: page.friend ? page.friend.server : ""
                    world: page.friend ? (page.friend.world || "") : ""
                    friendId: page.personId
                    onClicked: Friends.join(page.personId)
                }
                Button {
                    objectName: "personAccept"
                    visible: page.asks
                    variant: "primary"
                    iconName: "user-check"
                    text: qsTr("Accept")
                    onClicked: Friends.accept(page.personId)
                }
                Button {
                    objectName: "personDecline"
                    visible: page.asks
                    variant: "ghost"
                    text: qsTr("Decline")
                    onClicked: Friends.decline(page.personId)
                }
                Button {
                    objectName: "personAdd"
                    // Not while it is unknown whether they are one already.
                    visible: !page.isFriend && !page.asks && !page.blocked && page.name.length > 0 && !page.unanswered
                    variant: "primary"
                    iconName: page.asked ? "clock" : "user-plus"
                    enabled: !page.asked
                    text: page.asked ? qsTr("Asked") : qsTr("Add friend")
                    onClicked: Friends.add(page.name, page.personId)
                }
                Button {
                    objectName: "personFollow"
                    // Anybody, also somebody who shows nothing yet or does not use Portal: the service gives one answer for all.
                    visible: !page.isFriend && !page.blocked && page.name.length > 0 && !page.unanswered
                    iconName: page.facts.follows === true ? "check" : "rss"
                    text: page.facts.follows === true ? qsTr("Following") : qsTr("Follow")
                    tip: page.facts.follows === true ? qsTr("Stop following") : qsTr("You hear about what they make public. They can see that you follow them.")
                    onClicked: People.follow(page.personId, page.name, page.facts.follows !== true)
                }
                Button {
                    objectName: "personInviteToWorld"
                    visible: page.isFriend && Together.hosting && page.friend.presence !== "offline"
                    iconName: "door-open"
                    text: qsTr("Invite to your world")
                    onClicked: Together.inviteToWorld(page.personId, page.name)
                }
                Button {
                    id: packButton
                    objectName: "personInviteToPack"
                    visible: page.isFriend && !(Together.hosting && page.friend.presence !== "offline")
                    iconName: "send"
                    text: qsTr("Invite to a pack")
                    onClicked: packPicker.popup(packButton, 0, packButton.height + 4)
                }
                Button {
                    objectName: "personCompare"
                    visible: page.isFriend
                    variant: page.comparing === "asks" ? "primary" : "secondary"
                    iconName: page.comparing === "asked" ? "clock" : "scale"
                    text: page.comparing === "on" ? qsTr("Compare") : page.comparing === "asked" ? qsTr("Asked to compare") : page.comparing === "asks" ? qsTr("They want to compare") : qsTr("Compare")
                    tip: page.comparing === "asked" ? qsTr("Waiting for their yes. Press to take it back.") : ""
                    onClicked: page.compare()
                }
                IconButton {
                    id: moreButton
                    objectName: "personMore"
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: moreWays.popup(moreButton, 0, moreButton.height + 6)
                }
            }

            // What the two of you have together, before anything they have alone.
            Label {
                objectName: "personBetween"
                visible: page.between.length > 0
                width: Math.min(parent.width, 640)
                topPadding: 18
                text: page.between
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Column {
                visible: !page.own && page.mutual.length > 0
                width: parent.width
                topPadding: 18
                spacing: 8

                Label {
                    text: page.mutual.length === 1 ? qsTr("One friend in common") : qsTr("%1 friends in common").arg(page.mutual.length)
                    role: "small"
                    color: Theme.textMuted
                }
                Flow {
                    width: parent.width
                    spacing: 18

                    Repeater {
                        model: page.mutual.slice(0, 12)

                        PersonCard {
                            required property var modelData
                            small: true
                            uuid: modelData.id
                            name: modelData.name
                            width: Math.min(implicitWidth, 180)
                        }
                    }
                }
            }

            Item { width: 1; height: 32 }

            ProfileNotice {
                visible: page.state_ === "offline"
                iconName: "wifi-off"
                title: page.off ? qsTr("Your Portal account is off") : qsTr("Portal can't be reached right now")
                detail: page.off ? (page.own ? qsTr("What is here comes from this PC, and nobody else can see it.") : qsTr("Other people's profiles come with it."))
                      : page.shown && page.answer.at > 0 ? qsTr("This is what it showed %1.").arg(Social.ago(page.answer.at)) : qsTr("The rest of the profile shows once it answers.")
                actionText: page.off ? qsTr("Open Settings") : qsTr("Try again")
                onActed: page.off ? page.navigate("settings", { section: "portal" }) : page.own ? People.loadMine() : People.refresh(page.personId)
            }
            ProfileNotice {
                visible: page.state_ === "failed"
                iconName: "circle-alert"
                title: qsTr("The profile could not be opened")
                detail: page.answer.message || ""
                actionText: qsTr("Try again")
                onActed: page.own ? People.loadMine() : People.refresh(page.personId)
            }
            Item { width: 1; height: 18; visible: page.state_ === "offline" || page.state_ === "failed" }
            // Once, before the first of it goes to anybody.
            Rectangle {
                visible: page.own && page.seenAs === "self" && !page.editing && People.life.tell === true
                width: parent.width
                height: visible ? tellWords.implicitHeight + 32 : 0
                radius: Theme.radiusLg
                color: Theme.surface

                Column {
                    id: tellWords
                    x: 18
                    y: 16
                    width: parent.width - 36
                    spacing: 4

                    Label { text: qsTr("Show this page to your friends?"); role: "title"; width: parent.width }
                    Label {
                        width: Math.min(parent.width, 620)
                        text: (People.life.kept === false ? qsTr("They would see your line, badges, capes, earlier names and the friends you share.")
                                                          : qsTr("They would see your line, hours, firsts, statistics and packs, and your badges, capes, earlier names and the friends you share."))
                              + " " + qsTr("Nobody else will unless you say so, and nobody has seen any of it yet. You can change every part now or any time.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.25
                        bottomPadding: 8
                    }
                    Row {
                        spacing: 8
                        Button {
                            objectName: "personTold"
                            variant: "primary"
                            text: qsTr("Show my friends")
                            onClicked: People.toldWhoSees()
                        }
                        Button {
                            objectName: "personChoose"
                            enabled: page.mine.state === "ready"
                            text: qsTr("Choose who sees what")
                            onClicked: page.edit(true)
                        }
                    }
                }
            }
            Item { width: 1; height: 24; visible: page.own && page.seenAs === "self" && !page.editing && People.life.tell === true }
            // The page is full, but only here: somebody else would find it empty.
            ProfileNotice {
                id: unkept
                visible: page.own && page.mine.state === "ready" && People.life.kept === false
                iconName: "chart-column"
                title: qsTr("Only you see your hours and statistics")
                detail: qsTr("Portal does not keep your play statistics with your account, so your profile has nothing of them to show anybody. You can turn that on in Settings.")
                actionText: qsTr("Open Settings")
                onActed: page.navigate("settings", { section: "portal", query: qsTr("Keep my play statistics") })
            }
            Item { width: 1; height: 18; visible: unkept.visible }
            ProfileNotice {
                visible: page.own && page.mine.wordsHidden === true && page.seenAs === "self"
                tone: "warning"
                iconName: "flag"
                title: qsTr("Your line is not shown for now")
                detail: qsTr("Several players reported it, so somebody at Portal reads it first. Nobody else sees it until then. Writing another one does not change that.")
            }
            Item { width: 1; height: 18; visible: page.own && page.mine.wordsHidden === true && page.seenAs === "self" }

            // Not in yet: the shapes it will have.
            Column {
                visible: page.loading
                width: parent.width
                spacing: 14
                Skeleton { width: 220; height: 64 }
                Skeleton { width: parent.width; height: 128 }
                Skeleton { width: parent.width * 0.7; height: 48 }
            }

            // Nothing to see, said the same way whatever the reason.
            Column {
                visible: !page.loading && page.state_ === "ready" && (!page.shown || page.bare && !page.own)
                width: parent.width
                spacing: 4

                Label {
                    text: page.isFriend ? qsTr("Nothing here for friends yet") : qsTr("Nothing public on Portal")
                    role: "title"
                }
                Label {
                    width: Math.min(parent.width, 460)
                    visible: !page.isFriend
                    text: qsTr("Players choose who sees each part of their profile, and many have never opened Portal. Their skin and cape are what Minecraft shows.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
                Item { width: 1; height: 18 }
            }

            // The one choice in front of the eight.
            Loader {
                active: page.editing
                visible: active
                width: parent.width
                sourceComponent: ProfileAudience { page: here }
            }

            // ---- A life in Minecraft

            ProfileSection {
                id: lifeSection
                visible: page.life !== null || page.firsts.length > 0 || page.editing
                title: qsTr("A life in Minecraft")
                part: "hours"
                about: qsTr("your hours")
                page: page

                Row {
                    visible: page.life !== null
                    height: 62
                    spacing: 10

                    Label {
                        id: bigHours
                        anchors.bottom: parent.bottom
                        text: page.life ? PeopleWords.hours(page.life.total) : ""
                        role: "hero"
                        font.pixelSize: 56
                        tabular: true
                        color: page.tone
                    }
                    Label {
                        anchors.baseline: bigHours.baseline
                        text: page.life && page.life.since > 0 && page.split === null ? qsTr("hours since %1").arg(PeopleWords.month(page.life.since)) : qsTr("hours")
                        role: "heading"
                        color: Theme.textMuted
                    }
                }
                Label {
                    objectName: "lifeSplit"
                    visible: page.split !== null
                    width: parent.width
                    text: !page.split ? "" : page.life.since > 0 ? qsTr("%1 since %3, %2 from before or elsewhere").arg(PeopleWords.hours(page.split.dated)).arg(PeopleWords.hours(page.split.before)).arg(PeopleWords.month(page.life.since))
                         : qsTr("%1 with a date, %2 from before or elsewhere").arg(PeopleWords.hours(page.split.dated)).arg(PeopleWords.hours(page.split.before))
                    color: Theme.textMuted
                }
                Label {
                    visible: page.life === null && page.firsts.length === 0
                    width: parent.width
                    text: qsTr("Your hours show here once Portal has counted some.")
                    color: Theme.textDim
                }
                Item { width: 1; height: 12; visible: lifeLine.visible }
                LifeLine {
                    id: lifeLine
                    objectName: "personLifeLine"
                    width: parent.width
                    visible: page.life !== null && page.life.years !== undefined || page.firsts.length > 0
                    years: page.life && page.life.years ? page.life.years : ({})
                    months: page.life && page.life.months ? page.life.months : ({})
                    since: page.life && page.life.since ? page.life.since : 0
                    firsts: page.firsts
                    tone: page.tone
                    byMonth: page.stranger
                    onHeldChanged: figure.wings = held === "elytra"
                }
                Item { width: 1; height: 14; visible: page.moreHours }
                Button {
                    objectName: "personMoreHours"
                    x: -10
                    visible: page.moreHours
                    variant: "ghost"
                    size: "sm"
                    iconName: "clock"
                    text: qsTr("There may be more hours of yours")
                    onClicked: page.navigate("stats", {})
                }
                Item { width: 1; height: 36 }
            }

            // ---- What they are good at

            ProfileSection {
                visible: page.traits.length > 0 || page.editing
                title: page.own ? qsTr("What you are known for") : qsTr("Known for")
                part: "stats"
                about: qsTr("your statistics and firsts")
                page: page

                Grid {
                    id: traitGrid
                    width: parent.width
                    columns: width > 520 ? 2 : 1
                    columnSpacing: 28
                    rowSpacing: 16

                    Repeater {
                        model: page.traits

                        Column {
                            id: trait
                            required property var modelData
                            width: (traitGrid.width - (traitGrid.columns - 1) * 28) / traitGrid.columns
                            spacing: 1

                            Accessible.role: Accessible.StaticText
                            Accessible.name: trait.modelData.number + " " + trait.modelData.label + ". " + trait.modelData.like

                            Row {
                                spacing: 8
                                Label {
                                    id: traitNumber
                                    text: trait.modelData.number
                                    role: "display"
                                    tabular: true
                                }
                                Label {
                                    anchors.baseline: traitNumber.baseline
                                    text: trait.modelData.label
                                    role: "strong"
                                    color: Theme.textMuted
                                }
                            }
                            Label {
                                width: parent.width
                                visible: text.length > 0
                                text: trait.modelData.like
                                color: page.tone
                            }
                        }
                    }
                }
                Label {
                    visible: page.traits.length === 0
                    width: parent.width
                    text: qsTr("The few things that stand out in your worlds show here.")
                    color: Theme.textDim
                }
                Item { width: 1; height: 36 }
            }

            // ---- What they play

            ProfileSection {
                visible: page.packs.length > 0 || page.editing
                title: qsTr("Packs")
                part: "packs"
                about: qsTr("which packs you play")
                empty: page.packs.length === 0
                note: empty ? qsTr("Any from Modrinth or CurseForge you have played for an hour") : ""
                page: page

                // The one they play most, or put first, by its picture.
                ProfilePackLead {
                    id: packLead
                    visible: usable
                    width: parent.width
                    height: visible ? 128 : 0
                    pack: page.packs.length > 0 ? page.packs[0] : ({})
                    pinned: !!page.facts.pins && page.facts.pins.pack === pack.key
                    pinning: page.editing
                    onOpened: page.openPack(pack.key)
                    onPinToggled: People.change({ pins: { pack: pinned ? "" : pack.key } })
                }
                Item { width: 1; height: 10; visible: packLead.visible && page.packs.length > 1 }
                Grid {
                    id: packGrid
                    width: parent.width
                    columns: width > 520 ? 2 : 1
                    columnSpacing: 28
                    rowSpacing: 4

                    Repeater {
                        model: packLead.visible ? page.packs.slice(1, 7) : page.packs.slice(0, 6)

                        ProfilePack {
                            required property var modelData
                            width: (packGrid.width - (packGrid.columns - 1) * 28) / packGrid.columns
                            pack: modelData
                            pinned: !!page.facts.pins && page.facts.pins.pack === modelData.key
                            pinning: page.editing
                            onOpened: page.openPack(modelData.key)
                            onPinToggled: People.change({ pins: { pack: pinned ? "" : modelData.key } })
                        }
                    }
                }
                Item { width: 1; height: 36 }
            }

            // ---- What they think of what they played. Discover's own part, where this Portal has it: it takes no room
            // while there is nothing the reader may see.

            Loader {
                id: reviews
                objectName: "personReviews"
                width: parent.width
                height: item && item.visible ? item.implicitHeight + 36 : 0
                visible: height > 0
                active: typeof Reviews !== "undefined" && page.personId !== ""
                source: active ? "../discover/reviews/PersonReviews.qml" : ""
                onLoaded: {
                    item.personId = Qt.binding(() => page.personId)
                    item.opened.connect(hit => page.navigate("discover", { projectId: hit.id, type: hit.type }))
                }
            }

            // ---- Friends in common, on your own page while you edit: what it does and who may see it

            ProfileSection {
                visible: page.editing
                title: qsTr("Friends in common")
                part: "friends"
                about: qsTr("friends you have in common")
                empty: true
                note: qsTr("Which of their own friends are yours too, never the rest")
                page: page
            }

            // ---- Capes

            ProfileSection {
                visible: page.capes.length > 0 || page.editing
                title: qsTr("Capes")
                note: page.own && page.seenAs === "self" ? qsTr("Wear a cape once and it joins your profile") : ""
                part: "capes"
                about: qsTr("your capes")
                empty: page.capes.length === 0
                page: page

                Flow {
                    width: parent.width
                    spacing: 8

                    Repeater {
                        model: page.capes

                        ProfileCape {
                            required property var modelData
                            hash: modelData.hash
                            name: modelData.name || qsTr("A cape")
                            on: page.capeOn === modelData.hash
                            pinned: !!page.facts.pins && page.facts.pins.cape === modelData.hash
                            pinning: page.editing
                            onPicked: page.capeOn = on ? "" : modelData.hash
                            onPinToggled: People.change({ pins: { cape: pinned ? "" : modelData.hash } })
                        }
                    }
                }
                Item { width: 1; height: 36 }
            }

            // ---- Names

            ProfileNames {
                id: nameSection
                page: page
                player: player
                said: page.names
                current: page.name
                visible: count > 1 || page.editing
            }

            // ---- What this PC has seen of them

            ProfileSection {
                visible: page.isFriend && player.skins.length > 1
                title: qsTr("Skins you have seen on them")

                Flow {
                    id: skinWall
                    width: parent.width
                    spacing: 8

                    Repeater {
                        model: player.skins.slice(0, 12)

                        ProfileLookTile {
                            required property var modelData
                            width: 104
                            height: 172
                            skin: modelData
                            selected: page.skinOn !== null && page.skinOn.key === modelData.key
                            onClicked: page.skinOn = modelData.current || selected ? null : modelData
                        }
                    }
                }
                Label {
                    topPadding: 10
                    width: parent.width
                    text: qsTr("Kept on this PC only, from the day Portal first saw them.")
                    role: "small"
                    color: Theme.textDim
                }
                Item { width: 1; height: 36 }
            }

            Label {
                visible: !page.own && page.facts.at > 0
                width: parent.width
                text: qsTr("Last brought up to date %1").arg(PeopleWords.dayAgo(page.facts.at || 0))
                role: "small"
                color: Theme.textMuted
            }
        }
    }

    // How much of the list shows by how far down it is: it goes out under the bar, over whatever light is behind it.
    Rectangle {
        id: fade
        x: side.x
        y: side.y
        width: side.width
        height: side.height
        visible: false
        layer.enabled: side.fades
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 1 - Math.min(1, side.contentY / 24)) }
            GradientStop { position: Math.min(1, 28 / Math.max(1, side.height)); color: Theme.obsidian }
        }
    }

    Component {
        id: wordsLine

        Label {
            width: Math.min(parent ? parent.width : 0, 560)
            topPadding: 6
            text: page.facts.words || ""
            font.pixelSize: 16
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideRight
            maximumLineCount: 3
            lineHeight: 1.25
        }
    }
    Component {
        id: wordsField

        ProfileWords {
            page: here
            width: Math.min(parent ? parent.width : 0, 640)
        }
    }

    function compare() {
        if (comparing === "on")
            versus = true
        else if (comparing === "asks")
            compareQuestion.open()
        else if (comparing === "asked")
            People.compare(personId, name, false)
        else
            compareQuestion.open()
    }

    // ---- Menus and questions

    LazyMenu {
        id: packPicker
        menu: PackInviteMenu {
            id: packMenu
            personId: page.personId
            name: page.name
        }
    }
    LazyMenu {
        id: moreWays
        menu: Menu {
            id: moreMenu

            MenuItem {
                text: qsTr("Copy Minecraft name")
                iconName: "copy"
                onTriggered: {
                    player.copy(page.name)
                    App.toast("success", qsTr("Copied %1").arg(page.name), "")
                }
            }
            MenuItem {
                text: qsTr("Copy Minecraft UUID")
                iconName: "fingerprint"
                onTriggered: {
                    player.copy(player.dashedUuid)
                    App.toast("success", qsTr("Copied the UUID"), player.dashedUuid)
                }
            }
            MenuItem {
                objectName: "personSaveSkin"
                enabled: !!page.worn.file && page.worn.fallback !== true
                text: page.skinOn ? qsTr("Save this skin to your wardrobe") : qsTr("Save their skin to your wardrobe")
                iconName: "shirt"
                onTriggered: page.saveSkin()
            }
            MenuItem {
                text: qsTr("Look up on NameMC")
                iconName: "external-link"
                onTriggered: nameMcAsk.open()
            }
            MenuSeparator {}
            MenuItem {
                objectName: "personReport"
                visible: page.shown && (page.facts.words || "").length > 0
                height: visible ? implicitHeight : 0
                text: qsTr("Report what they wrote...")
                iconName: "flag"
                onTriggered: reportAsk.build().ask()
            }
            MenuItem {
                objectName: "personStopCompare"
                visible: page.comparing === "on"
                height: visible ? implicitHeight : 0
                text: qsTr("Stop comparing")
                iconName: "scale"
                onTriggered: page.askStop()
            }
            MenuItem {
                objectName: "personBlock"
                visible: !page.blocked
                height: visible ? implicitHeight : 0
                text: qsTr("Block...")
                iconName: "ban"
                destructive: true
                onTriggered: blockAsk.open()
            }
            MenuItem {
                objectName: "personUnblock"
                visible: page.blocked
                height: visible ? implicitHeight : 0
                text: qsTr("Unblock")
                iconName: "ban"
                onTriggered: Together.unblock(page.personId)
            }
            MenuItem {
                objectName: "personRemove"
                visible: page.isFriend
                height: visible ? implicitHeight : 0
                text: qsTr("Remove friend...")
                iconName: "user-minus"
                destructive: true
                onTriggered: removeAsk.open()
            }
        }
    }

    function saveSkin() {
        const skin = skinOn || page.worn
        const saved = Wardrobe.addFromFile(skin.file, name)
        // The wardrobe says itself why a file could not go in.
        if (!saved)
            return
        Wardrobe.setArmStyle(saved.id, skin.slim === true)
        App.toast("success", qsTr("Saved %1's skin to your wardrobe").arg(name), qsTr("It is called %1 there, so it stays clear whose design it is.").arg(saved.name || name))
    }

    LazyDialog {
        id: everyoneAsk
        dialog: Dialog {
            id: everyoneDialog
            objectName: "everyoneDialog"
            property var parts: []
            property string about: ""
            title: qsTr("Show %1 to everyone?").arg(about)
            subtitle: qsTr("Every player with a Portal account can see it then, also people you do not know. You can change it back any time; what somebody already saw, they saw.")
            actions: [
                Button {
                    text: qsTr("Keep it as it is")
                    onClicked: everyoneDialog.close()
                },
                Button {
                    objectName: "everyoneConfirm"
                    variant: "primary"
                    iconName: "globe"
                    text: qsTr("Show to everyone")
                    onClicked: {
                        const who = {}
                        for (const part of everyoneDialog.parts)
                            who[part] = "everyone"
                        People.change({ who: who })
                        everyoneDialog.close()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: compareQuestion
        dialog: Dialog {
            id: compareAsk
            objectName: "compareAsk"
            title: page.comparing === "asks" ? qsTr("Compare with %1?").arg(page.name) : qsTr("Ask %1 to compare?").arg(page.name)
            subtitle: qsTr("You both see your numbers side by side: your hours, what you did and your first times, also in packs you both play. What you hide from friends stays hidden here too. Either of you can stop it any time, and it is gone for both.")
            actions: [
                Button {
                    text: page.comparing === "asks" ? qsTr("No") : qsTr("Cancel")
                    onClicked: {
                        if (page.comparing === "asks")
                            People.compare(page.personId, page.name, false)
                        compareAsk.close()
                    }
                },
                Button {
                    objectName: "compareYes"
                    variant: "primary"
                    iconName: "scale"
                    text: page.comparing === "asks" ? qsTr("Yes, compare") : qsTr("Ask")
                    onClicked: {
                        People.compare(page.personId, page.name, true)
                        compareAsk.close()
                    }
                }
            ]
        }
    }
    // It ends for the other one too, so it is asked once.
    function askStop() {
        stopAsk.open()
    }
    LazyDialog {
        id: stopAsk
        dialog: Dialog {
            id: stopDialog
            objectName: "compareStopAsk"
            title: qsTr("Stop comparing with %1?").arg(page.name)
            subtitle: qsTr("It ends for both of you. To compare again, one of you asks and the other says yes.")
            actions: [
                Button {
                    variant: "ghost"
                    text: qsTr("Cancel")
                    onClicked: stopDialog.close()
                },
                Button {
                    objectName: "compareStopYes"
                    text: qsTr("Stop comparing")
                    onClicked: {
                        People.compare(page.personId, page.name, false)
                        stopDialog.close()
                        page.leaveCompare()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: reportAsk
        dialog: Dialog {
            id: reportDialog
            objectName: "reportDialog"
            property string why: "rude"
            // What was read, kept while this is open: they may change it, or be blocked, meanwhile.
            property string said: ""
            function ask() {
                said = page.facts.words || ""
                why = "rude"
                open()
            }
            title: qsTr("Report what %1 wrote").arg(page.name)
            subtitle: "\"" + said + "\""
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: [
                        { value: "rude", label: qsTr("It is mean or hateful") },
                        { value: "sexual", label: qsTr("It is sexual") },
                        { value: "private", label: qsTr("It gives away something private") },
                        { value: "pretending", label: qsTr("It pretends to be somebody else") },
                        { value: "other", label: qsTr("Something else") }
                    ]
                    Button {
                        required property var modelData
                        width: parent.width
                        variant: reportDialog.why === modelData.value ? "secondary" : "ghost"
                        iconName: reportDialog.why === modelData.value ? "circle-check" : "circle"
                        text: modelData.label
                        onClicked: reportDialog.why = modelData.value
                    }
                }
            }
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: reportDialog.close()
                },
                Button {
                    objectName: "reportConfirm"
                    variant: "danger"
                    iconName: "flag"
                    text: qsTr("Report")
                    onClicked: {
                        People.report(page.personId, reportDialog.why, reportDialog.said)
                        reportDialog.close()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: followsLists
        dialog: FollowsDialog {
            id: followsDialog
            onChooseRequested: page.edit(true)
        }
    }
    LazyDialog {
        id: nameMcAsk
        dialog: Dialog {
            id: nameMcDialog
            title: qsTr("Open NameMC?")
            subtitle: qsTr("NameMC is another site that keeps old names, skins and capes of Minecraft players. It opens in your browser and learns that somebody looked up %1. Portal takes nothing from it.").arg(page.name)
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: nameMcDialog.close()
                },
                Button {
                    variant: "primary"
                    iconName: "external-link"
                    text: qsTr("Open in browser")
                    onClicked: {
                        App.openExternal("https://namemc.com/profile/" + player.dashedUuid)
                        nameMcDialog.close()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: removeAsk
        dialog: Dialog {
            id: removeDialog
            title: qsTr("Remove %1 from your friends?").arg(page.name)
            subtitle: qsTr("You stop seeing each other online, and comparing ends. Packs you share with them stay shared. Undo on the message takes it back; after that, adding them again sends a request they have to accept.")
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: removeDialog.close()
                },
                Button {
                    objectName: "personRemoveConfirm"
                    variant: "danger"
                    iconName: "user-minus"
                    text: qsTr("Remove")
                    onClicked: {
                        Friends.remove(page.personId)
                        removeDialog.close()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: blockAsk
        dialog: Dialog {
            id: blockDialog
            objectName: "personBlockDialog"
            readonly property bool open_: Object.keys(page.who).some(part => page.who[part] === "everyone")
            title: qsTr("Block %1?").arg(page.name)
            subtitle: qsTr("They come off your friends list. They can no longer send you requests, follow you, compare with you, see your profile or read your reviews, and you do not see theirs. They are not told.")
                      + (open_ ? "\n\n" + qsTr("Parts of your profile are open to everyone, so somebody with a second account could still read those.") : "")
            property bool reports: false
            onAboutToShow: {
                reports = false
                if (!page.mine.who)
                    People.loadMine()
            }
            Button {
                objectName: "personBlockReport"
                visible: (page.facts.words || "").length > 0
                variant: blockDialog.reports ? "secondary" : "ghost"
                iconName: blockDialog.reports ? "circle-check" : "circle"
                text: qsTr("Report what they wrote as well")
                Accessible.checkable: true
                Accessible.checked: blockDialog.reports
                onClicked: blockDialog.reports = !blockDialog.reports
            }
            actions: [
                Button {
                    visible: blockDialog.open_
                    text: qsTr("Make everything friends only")
                    onClicked: {
                        const who = {}
                        for (const part of Object.keys(page.who)) {
                            if (page.who[part] === "everyone")
                                who[part] = "friends"
                        }
                        People.change({ who: who })
                    }
                },
                Button {
                    text: qsTr("Cancel")
                    onClicked: blockDialog.close()
                },
                Button {
                    objectName: "personBlockConfirm"
                    variant: "danger"
                    iconName: "ban"
                    text: qsTr("Block")
                    onClicked: {
                        // First: once they are blocked, what they wrote is gone from here.
                        if (blockDialog.reports)
                            reportAsk.build().ask()
                        Together.block(page.personId, page.name)
                        blockDialog.close()
                    }
                }
            ]
        }
    }

    // ---- The two of you, one against the other, in place of the profile

    property bool versus: false
    // Back, from wherever it is pressed, is back to the profile first. Says whether there was something to leave.
    function leaveCompare() {
        if (!versus)
            return false
        versus = false
        page.forceActiveFocus()
        return true
    }
    Loader {
        id: versusHost
        objectName: "compareHost"
        anchors.fill: parent
        z: 4
        active: page.versus
        sourceComponent: CompareView {
            page: here
            them: page.name
            onCloseRequested: page.leaveCompare()
        }
        onLoaded: item.arrive(Pad.active || back.activeFocus)
    }

    Connections {
        target: People
        function onRefused(message) {
            App.toast("error", qsTr("That was not saved"), message)
        }
    }
}
