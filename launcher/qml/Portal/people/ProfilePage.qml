import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords
import "PeopleLinks.js" as PeopleLinks
import "../friends"
import "../discover/reviews"
import "../friends/Social.js" as Social
import "Looks.js" as Looks
import "Compare.js" as Compare

// Somebody's profile, or your own, laid over whatever page is open: who they are, what they have made of Minecraft and
// what the two of you have together. The service sends only what this player may see, so a part that is not here was not
// sent; the page never hides anything itself.
//
// Your own is the same page, part for part. Editing changes nothing about it either: your lines are written where they
// stand, and what is picked is picked right under the picture. Who sees what is chosen in Settings; "View as" on top, and
// Settings, show the page as a friend or anybody else gets it.
FocusScope {
    id: page

    property string personId
    property string personName

    // Which place of the profile is open: overview, statistics, wardrobe, played or reviews. The way back remembers it.
    property string place: "overview"
    // Going there from a tab or a link; from something further down it begins at the top again.
    function openPlace(name) {
        if (place === name)
            return
        // What was typed is kept, and is there again with the next Edit.
        if (editing)
            edit(false)
        place = name
        side.contentY = 0
    }

    signal closeRequested()
    signal navigate(string to, var args)

    readonly property int gutter: 28
    readonly property bool narrow: width < 640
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
    // The service has answered about them once, also when the connection is gone since.
    readonly property bool heard: facts.shown !== undefined || state_ === "ready"
    readonly property bool loading: state_ === "loading" && !shown
    // The player turned it off. That is not a fault, and trying again would not help.
    readonly property bool off: state_ === "offline" && !Together.enabled
    // While Portal is still signing in: nothing is wrong yet.
    readonly property bool arriving: own && !off && !People.available && Together.state === "connecting"
    // The service no longer works with a Portal this old: only an update helps.
    readonly property bool tooOld: !off && !People.available && Together.outdated
    readonly property bool unanswered: loading || state_ === "offline" || state_ === "failed"
    readonly property var friend: own ? null : Friends.all.length >= 0 ? Friends.byId(personId) : null
    readonly property bool isFriend: friend !== null
    readonly property bool blocked: !own && Together.blocked.some(b => (b.userId || b.id) === personId)
    readonly property bool asked: !own && Friends.outgoing.some(r => r.userId === personId)
    readonly property bool asks: !own && Friends.requests.some(r => r.userId === personId)
    readonly property string name: facts.name || (friend ? friend.name : "") || player.name || personName
    readonly property var badges: facts.badges || []
    // Nobody reports Portal's own staff.
    readonly property bool staff: badges.some(b => b.id === "staff")
    readonly property var who: mine.who || ({})
    readonly property var seen: player
    // The page by another name, for what is built later: there `page: page` would mean itself.
    readonly property var here: page
    readonly property bool stranger: !own && !isFriend || seenAs === "everyone"
    // A friend who hides their hours and statistics, or has none yet, is nobody to compare with.
    readonly property bool comparable: comparing === "on" && (!!facts.hours || !!facts.stats || (facts.best || []).length > 0)
    readonly property string comparing: People.compares.length >= 0 ? People.comparing(personId) : ""

    // Your own hours come from this PC's record, which knows the last hour played; everybody else gets the card.
    readonly property var record: own && seenAs === "self" && (People.life.total || 0) >= 3600 ? People.life : null
    readonly property var life: record ? { total: record.total, since: record.since, years: record.years, months: record.months } : facts.hours || null
    // The hours with a date and those from before, when there are both.
    readonly property var split: life ? PeopleWords.split(life, stranger) : null
    readonly property var traits: {
        const roads = {}
        return ((record && record.card && record.card.best) || facts.best || []).map(b => PeopleWords.trait(b.key, b.n, roads)).filter(t => t !== null).slice(0, 4)
    }
    // Everything counted, by what it is about, as in the comparison.
    readonly property var counts: Compare.countsOf((record && record.card && record.card.stats) || facts.stats || {})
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
    // There is something of what everybody shows: earlier skins and names, and capes.
    readonly property bool dressed: earlier.length > 0 || capes.length > 0 || names.length > 0
    readonly property var shared: isFriend ? Sharing.packs.filter(p => p.ownerId === personId || p.members.some(m => m.userId === personId)) : []
    // The two of you in a sentence or two: only what there is to say.
    readonly property string between: {
        if (!isFriend)
            return ""
        const said = []
        const met = player.met.length > 0 ? player.met[0] : null
        if (met)
            said.push(met.instance ? qsTr("Last played together %1, in %2.").arg(PeopleWords.dayAgo(met.last)).arg(met.instance) : qsTr("Last played together %1.").arg(PeopleWords.dayAgo(met.last)))
        if (shared.length === 1)
            said.push(qsTr("You share %1.").arg(shared[0].name))
        else if (shared.length > 1)
            said.push(qsTr("You share %1 packs.").arg(shared.length))
        // One of them alone is a line, not a sentence.
        return said.length === 1 ? said[0].replace(/[.\u3002]$/, "") : said.join(" ")
    }
    readonly property bool bare: shown && !life && traits.length === 0 && counts.length === 0 && packs.length === 0

    // ---- The light of the page, out of the colours of their skin

    readonly property var ownSkin: {
        const skin = own && Busts.revision >= 0 ? Busts.account(personId) : null
        return skin && skin.file ? skin : null
    }
    readonly property var worn: ownSkin || player.wearing
    readonly property var light: page.worn.file && People.light ? People.light(page.worn.file) : ({})
    readonly property color keyLight: light.key ? light.key : Theme.accent
    readonly property color fillLight: light.fill ? light.fill : keyLight

    // ---- What they have worn

    readonly property var looks: {
        const said = People.revision >= 0 ? facts.skins || [] : []
        // The service answered, and that is all: what this PC remembers beside it may be a skin they hid.
        const all = Looks.list(said, own || heard ? [] : player.skins, hash => People.skin(hash))
        const now = all.length > 0 && all[0].now ? all[0] : null
        // What is worn is known first hand: from the account here, or from Minecraft a moment ago.
        if (page.worn.file && page.worn.fallback !== true) {
            if (now)
                all[0] = Object.assign({}, now, { file: String(page.worn.file), slim: page.worn.slim === true })
            else
                all.unshift({ key: "now", hash: "", file: String(page.worn.file), slim: page.worn.slim === true, title: qsTr("Now"), now: true, own: false, hidden: false, seen: true })
        }
        return all
    }
    // What everybody sees of it, on your own page too. What you hid is in the wardrobe.
    readonly property var earlier: looks.filter(l => !l.now && !l.hidden)
    readonly property var reviewed: Reviews.revision >= 0 && personId !== "" ? Reviews.person(personId).reviews : []
    readonly property var recommended: reviewed.filter(r => r.answer > 1)
    // The last one was removed: its place went with it. While they are being asked for again nobody knows that yet.
    onReviewedChanged: if (place === "reviews" && reviewed.length === 0 && Reviews.person(personId).state !== "loading") place = "overview"
    // There is anything to count or to date.
    readonly property bool measured: life !== null || counts.length > 0 || traits.length > 0
    readonly property var places: {
        const out = [{ key: "overview", label: qsTr("Overview") }]
        if (measured)
            out.push({ key: "statistics", label: qsTr("Statistics") })
        if (looks.length > 0 || capes.length > 0 || names.length > 0)
            out.push(looks.length > 1 ? { key: "wardrobe", label: qsTr("Wardrobe"), count: looks.length } : { key: "wardrobe", label: qsTr("Wardrobe") })
        if (packs.length > 0)
            out.push({ key: "played", label: qsTr("Played") })
        if (reviewed.length > 0)
            out.push({ key: "reviews", label: qsTr("Reviews"), count: reviewed.length })
        return out
    }
    // Seen by somebody else a place may not be there at all. The wardrobe is the same for everybody.
    onSeenAsChanged: if (place !== "wardrobe") place = "overview"
    readonly property bool first: place === "overview" || editing
    readonly property string stagePicture: banner.picture

    // From the short list on the first page to all of them.
    function showNames() {
        openPlace("wardrobe")
        Qt.callLater(() => {
            if (wardrobe.item)
                side.contentY = Math.max(0, Math.min(lower.y + wardrobe.y + wardrobe.item.namesAt - 96, side.contentHeight - side.height))
        })
    }
    // From Lately: that one skin on their stage.
    property string lookAsked: ""
    function showLook(hash) {
        lookAsked = hash
        openPlace("wardrobe")
        Qt.callLater(page.placeLook)
    }
    function placeLook() {
        if (lookAsked.length === 0 || !wardrobe.item)
            return
        const there = looks.find(l => l.hash === lookAsked)
        if (there) {
            wardrobe.item.show(there.key)
            lookAsked = ""
        }
    }
    onLooksChanged: if (lookAsked.length > 0) Qt.callLater(page.placeLook)

    function openPack(key) {
        const known = People.pack(key)
        if (known.state !== "ready")
            return
        page.navigate("discover", { projectId: key.startsWith("curseforge:") ? "cf:" + key.slice(11) : key.slice(9), type: "modpack" })
    }
    // Your own profile is here, as the account has it, and nothing is on its way there.
    readonly property bool chosen: mine.state === "ready" && mine.saving !== true
    property bool finishing: false     // Save was pressed, and the account has not said yes yet
    property bool toEdit: false        // came here to write, and the profile is not in yet
    onChosenChanged: {
        if (!chosen)
            return
        if (toEdit)
            edit(true)
        else if (finishing)
            saved()
    }
    function save() {
        const form = editor.item
        if (!form || finishing)
            return
        if (form.wrong.length > 0) {
            App.toast("error", qsTr("That was not saved"), form.wrong)
            return
        }
        const change = form.change()
        if (Object.keys(change).length === 0) {
            edit(false)
            return
        }
        finishing = true
        People.change(change)
    }
    function saved() {
        if (editor.item)
            editor.item.forget()
        edit(false)
        App.toast("success", qsTr("Your profile is saved"), "")
    }
    function cancel() {
        if (editor.item)
            editor.item.forget()
        edit(false)
    }
    // `line` is where the keyboard goes: as, words or place.
    function edit(on, line) {
        toEdit = false
        finishing = false
        if (on && !editing)
            banner.hold()
        editing = on
        side.contentY = 0
        if (on) {
            seenAs = "self"
            place = "overview"
            Qt.callLater(() => banner.take(line || "as"))
        } else {
            Qt.callLater(() => page.forceActiveFocus())
        }
    }
    // What the counts and links show. While you write, the links you have picked so far.
    readonly property var told: typed ? Object.assign({}, facts, { links: (mine.connections || []).filter(c => typed.links.indexOf(c.site) >= 0) }) : facts
    function openPrivacy() {
        page.navigate("settings", { section: "portal", row: "profile" })
    }
    function link() {
        // By the number or the id: a name changes hands.
        player.copy(PeopleLinks.profileAddress(personId, name, own ? People.myNumber : facts.number))
        App.toast("success", qsTr("Copied the link to this profile"), qsTr("People who open it have to sign in, and only see what this profile shows them."))
    }

    // For scripted runs.
    function probe() {
        return { person: personId, name: name, number: facts.number, state: state_, place: place, looks: looks.length, reviews: reviewed.length, shown: shown, own: own, friend: isFriend, editing: editing, seenAs: seenAs,
                 badges: badges.map(b => b.id), traits: traits.length, packs: packs.length, capes: capes.length, names: names.length,
                 light: String(keyLight), narrow: narrow, compare: versusHost.item ? versusHost.item.probe() : null, height: Math.round(side.contentHeight) }
    }

    Connections {
        target: People
        // The choice did not get there: it is as it was, and the player sees that before anything is shown to anybody.
        function onRefused() { page.finishing = false }
        // Signed out while it was on its way: what was typed is still there to be saved again.
        function onAvailableChanged() { if (!People.available) page.finishing = false }
    }

    onPersonIdChanged: {
        editing = false
        finishing = false
        toEdit = false
        seenAs = "self"
        versus = false
        place = "overview"
        lookAsked = ""
        bookAsked = false
        side.contentY = 0
        // As it is now, when it was looked at before.
        if (personId === People.myId && mine.state && mine.state !== "loading")
            People.loadMine()
    }
    Component.onCompleted: {
        page.forceActiveFocus()
        reveal = 1
    }
    // Opened: `byKey` shows where the keyboard is, `toCompare` came from somebody's question, `writing` wants the form,
    // and `as` shows your own page the way a friend or everyone gets it.
    function arrive(byKey, toCompare, writing, as, look, book) {
        if (look)
            showLook(look)
        if (book)
            Qt.callLater(page.toBook, book)
        if (own && (as === "friend" || as === "everyone") && People.available)
            seenAs = as
        if (writing && own && People.available) {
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

    function atBook() {
        const top = lower.y + beside.y + guestBook.y + (guestBook.target ? guestBook.target.mapToItem(guestBook, 0, 0).y - 170 : 0)
        bookAt = Math.max(0, Math.min(side.contentHeight - side.height, top - 90))
        side.contentY = bookAt
    }
    // What stands above it may still be coming in: it stays in view until that has settled, or until they scroll.
    property real bookAt: 0
    Timer { id: bookStill; interval: 6000 }
    Connections {
        target: bookStill.running ? guestBook : null
        function onYChanged() { Qt.callLater(page.atBook) }
        function onTargetChanged() { Qt.callLater(page.atBook) }
    }
    Connections {
        target: bookStill.running ? side : null
        function onContentHeightChanged() { Qt.callLater(page.atBook) }
        // By the wheel, a finger or the scroll bar: wherever it was not put.
        function onContentYChanged() {
            if (Math.abs(side.contentY - page.bookAt) > 1)
                bookStill.stop()
        }
    }
    // Something in the comments was opened, and is brought into view if it is not there already.
    function bring(item) {
        bookStill.stop()
        const y = item.mapToItem(side.contentItem, 0, 0).y
        if (y + item.height + 40 > side.contentY + side.height)
            side.contentY = Math.min(Math.max(0, side.contentHeight - side.height), y + item.height + 40 - side.height)
        else if (y < side.contentY + bar.height + 20)
            side.contentY = Math.max(0, y - bar.height - 20)
    }

    // Down to the comments, once it is there.
    property bool bookAsked: false
    // `line` is the number of the comment somebody came for, or true for all of them.
    property int bookLine: 0
    function toBook(line) {
        if (line !== undefined)
            bookLine = line === true ? 0 : line
        if (place !== "overview")
            openPlace("overview")
        bookAsked = !guestBook.visible
        if (guestBook.visible) {
            bookStill.restart()
            Qt.callLater(() => {
                if (page.bookLine > 0)
                    guestBook.seek(page.bookLine)
                page.atBook()
                if (page.bookLine === 0)
                    guestBook.write()
            })
        }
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
        if (page.editing) {
            // What was typed is kept, and is there again with the next Edit.
            page.edit(false)
        } else if (page.seenAs !== "self") {
            page.seenAs = "self"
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

    WinterSnow {
        id: snow
        visible: !page.versus
        // The bar with Save is there then.
        lies: !page.editing
    }

    // ---- Everything, on one page that scrolls

    // What stands in the picture: what is typed while you write, what the account has otherwise.
    readonly property var typed: editing && editor.item ? editor.item.draft : null
    readonly property var wornPack: {
        if (typed)
            return packs.find(p => p.key === typed.pack) || (packs.length > 0 ? packs[0] : null)
        return packs.length > 0 ? packs[0] : null
    }
    readonly property string pinnedCape: typed ? typed.cape : facts.pins && facts.pins.cape ? facts.pins.cape : ""

    Flickable {
        id: side
        objectName: "personSide"
        visible: !page.versus
        width: parent.width
        height: parent.height - (page.editing ? saveBar.height : 0)
        contentHeight: body.height + 56 + snow.room
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel { flickable: side }
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: body
            readonly property bool wide: width >= 900
            x: Math.round((side.width - width) / 2)
            width: Math.min(1240, side.width - 2 * page.gutter)
            spacing: 0
            transform: Translate { y: Theme.reduceMotion ? 0 : (1 - page.reveal) * 14 }

            // The picture may reach under the bar; the small head stands clear of it.
            Item { width: 1; height: bar.height - (page.first ? 14 : 0) }

            ProfileBanner {
                id: banner
                objectName: "personBanner"
                visible: page.first
                width: parent.width
                scene: page.typed ? page.typed.scene : page.facts.pins && page.facts.pins.scene ? page.facts.pins.scene : ""
                shadow: page.typed ? page.typed.shadow : !page.facts.pins || page.facts.pins.shadow !== false
                uuid: page.personId
                name: page.name
                badges: page.badges
                own: page.own && page.seenAs === "self"
                form: page.editing ? editor.item : null
                changeable: own && !page.editing && People.available && page.mine.state === "ready" && page.mine.muted !== true
                onChangeRequested: line => page.edit(true, line)
                goesBy: page.typed ? page.typed.as : page.facts.as || ""
                pronouns: page.typed ? page.typed.pronouns : page.facts.pronouns || ""
                words: page.typed ? page.typed.words : page.facts.words || ""
                facts: {
                    const out = []
                    // While you write it has a line of its own.
                    const place = page.typed ? "" : page.facts.place || ""
                    if (place.length > 0)
                        out.push({ key: "place", icon: "map-pin", text: place })
                    const since = PeopleWords.joined(page.facts.minecraft || 0, page.facts.joined || 0)
                    if (since.minecraft.length > 0)
                        out.push({ key: "minecraft", icon: "gamepad-2", text: since.minecraft })
                    if (since.portal.length > 0)
                        out.push({ key: "joined", icon: "hexagon", text: since.portal })
                    // As it stands in the address of the profile.
                    if (page.facts.number !== undefined)
                        out.push({ key: "number", icon: "hash", text: qsTr("Profile number %1").arg(String(page.facts.number)) })
                    const friends = page.isFriend ? page.facts.friendsSince || page.friend.friendSince || 0 : 0
                    if (friends > 0)
                        out.push({ key: "since", icon: "users", text: qsTr("Friends since %1").arg(PeopleWords.month(friends)) })
                    return out
                }
                pack: page.wornPack
                tone: page.keyLight
                playing: page.friend !== null && page.friend.presence === "playing"
                standing: {
                    if (page.own)
                        return page.seenAs === "friend" ? qsTr("This is what a friend sees") : page.seenAs === "everyone" ? qsTr("This is what everyone on Portal sees") : ""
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
                onPackOpened: if (page.wornPack) page.openPack(page.wornPack.key)

                figure.player: player
                figure.keyLight: page.keyLight
                figure.fillLight: page.fillLight
                figure.ownSkin: page.ownSkin
                figure.capeFile: People.revision < 0 ? "" : page.pinnedCape.length > 0 ? People.cape(page.pinnedCape) : ""

                actions: Flow {
                    id: actions
                    y: 16
                    visible: People.available && !page.editing && page.seenAs === "self"
                    width: parent ? parent.width : 0
                    height: visible ? implicitHeight : 0
                    spacing: 8

                    Button {
                        objectName: "personEdit"
                        visible: page.own
                        enabled: page.mine.state === "ready"
                        onArt: true
                        iconName: "pencil"
                        text: qsTr("Edit profile")
                        onClicked: page.edit(true)
                    }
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
                        onArt: true
                        text: qsTr("Decline")
                        onClicked: Friends.decline(page.personId)
                    }
                    Button {
                        objectName: "personAdd"
                        // Not while it is unknown whether they are one already.
                        visible: !page.own && !page.isFriend && !page.asks && !page.blocked && page.name.length > 0 && !page.unanswered
                        variant: page.asked ? "secondary" : "primary"
                        onArt: page.asked
                        iconName: page.asked ? "x" : "user-plus"
                        text: page.asked ? qsTr("Cancel request") : qsTr("Add friend")
                        onClicked: page.asked ? Friends.cancelRequest(page.personId) : Friends.add(page.name, page.personId)
                    }
                    Button {
                        objectName: "personFollow"
                        // Anybody, also somebody who shows nothing yet or does not use Portal: the service gives one answer for all.
                        visible: !page.own && !page.isFriend && !page.blocked && page.name.length > 0 && !page.unanswered
                        onArt: true
                        iconName: page.facts.follows === true ? "check" : "rss"
                        text: page.facts.follows === true ? qsTr("Following") : qsTr("Follow")
                        tip: page.facts.follows === true ? qsTr("Unfollow") : qsTr("You hear about what they make public. They can see that you follow them.")
                        onClicked: People.follow(page.personId, page.name, page.facts.follows !== true)
                    }
                    Button {
                        objectName: "personWrite"
                        visible: page.isFriend && Chat.on
                        onArt: true
                        iconName: "message-circle"
                        text: qsTr("Message")
                        onClicked: Chat.open(page.personId)
                    }
                    Button {
                        objectName: "personInviteToWorld"
                        visible: page.isFriend && Together.hosting && page.friend.presence !== "offline"
                        onArt: true
                        iconName: "door-open"
                        text: qsTr("Invite to your world")
                        onClicked: Together.inviteToWorld(page.personId, page.name)
                    }
                    Button {
                        id: packButton
                        objectName: "personInviteToPack"
                        visible: page.isFriend && !(Together.hosting && page.friend.presence !== "offline")
                        onArt: true
                        iconName: "send"
                        text: qsTr("Invite to a pack")
                        onClicked: packPicker.popup(packButton, 0, packButton.height + 4)
                    }
                    Button {
                        objectName: "personCompare"
                        visible: page.isFriend && page.comparable
                        onArt: true
                        iconName: "scale"
                        text: qsTr("Compare")
                        onClicked: page.compare()
                    }
                    Button {
                        id: moreButton
                        objectName: "personMore"
                        onArt: true
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        onClicked: (page.own ? ownWays : moreWays).popup(moreButton, 0, moreButton.height + 6)
                    }
                }
            }

            ProfileHead {
                objectName: "personHead"
                visible: !page.first
                width: parent.width
                uuid: page.personId
                name: page.name
                goesBy: page.facts.as || ""
                standing: banner.standing
                playing: banner.playing
                picture: banner.picture
                onFaceOpened: page.openPlace("overview")
                actions: [
                    JoinButton {
                        height: Theme.controlHeight
                        visible: page.friend !== null && Friends.canJoin(page.friend) && page.seenAs === "self"
                        primary: page.place !== "wardrobe"
                        instance: page.friend && page.friend.instanceId.length > 0 ? Library.byId(page.friend.instanceId) : null
                        invite: page.friend && page.friend.inviteId.length > 0 ? Friends.inviteById(page.friend.inviteId) : null
                        friendName: page.name
                        packName: page.friend ? page.friend.playing : ""
                        server: page.friend ? page.friend.server : ""
                        world: page.friend ? (page.friend.world || "") : ""
                        friendId: page.personId
                        onClicked: Friends.join(page.personId)
                    },
                    Button {
                        id: headMore
                        visible: page.seenAs === "self" && People.available
                        onArt: true
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        onClicked: (page.own ? ownWays : moreWays).popup(headMore, 0, headMore.height + 6)
                    }
                ]
            }
            Item { width: 1; height: 18; visible: placeTabs.visible }
            Tabs {
                id: placeTabs
                objectName: "personPlaces"
                visible: !page.editing && page.places.length > 1
                width: parent.width
                tabs: page.places
                current: page.place
                onPicked: key => page.openPlace(key)
            }

            // ---- While you write: what is picked instead of typed

            Item { width: 1; height: 16; visible: page.editing }
            Loader {
                id: editor
                active: page.editing
                visible: active
                width: parent.width
                sourceComponent: ProfileEdit { page: here; enabled: !page.finishing }
            }

            // ---- Who they are, in a line or two

            Column {
                visible: page.place === "overview" && (!page.editing || !body.wide)
                width: parent.width
                topPadding: height > 20 ? 20 : 0
                spacing: 16

                ProfileFacts {
                    visible: !body.wide && any
                    width: parent.width
                    profile: page.told
                    lists: page.openLists
                    onListRequested: list => page.openFollows(list)
                    onCopyRequested: text => player.copy(text)
                }

                // Looked at as somebody else, a page with nothing on it says why instead of only being empty.
                Label {
                    objectName: "personBare"
                    visible: page.own && page.seenAs !== "self" && page.reviewed.length === 0 && page.packs.length === 0 && !page.life
                    width: Math.min(parent.width, 760)
                    text: page.seenAs === "everyone" ? qsTr("People who aren't your friends only see this. You can change that in Settings, under Your profile.")
                                                     : qsTr("Your friends only see this. You can change that in Settings, under Your profile.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }

                // What the two of you have together, before anything they have alone: your friends, then your days.
                Flow {
                    visible: page.between.length > 0 || (!page.own && page.mutual.length > 0)
                    width: parent.width
                    spacing: 18

                    Label {
                        objectName: "personBetween"
                        visible: page.between.length > 0
                        width: Math.min(parent.width, 760, Math.ceil(implicitWidth))
                        height: Math.max(32, implicitHeight)
                        verticalAlignment: Text.AlignVCenter
                        text: page.between
                        font.pixelSize: 14
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                    Label {
                        visible: !page.own && page.mutual.length > 0
                        height: 32
                        verticalAlignment: Text.AlignVCenter
                        text: page.mutual.length === 1 ? qsTr("One friend in common") : qsTr("%1 friends in common").arg(page.mutual.length)
                        font.pixelSize: 14
                        color: Theme.textMuted
                    }
                    Repeater {
                        model: page.own ? [] : page.mutual.slice(0, 12)

                        PersonCard {
                            required property var modelData
                            small: true
                            uuid: modelData.id
                            name: modelData.name
                            width: Math.min(implicitWidth, 180)
                        }
                    }
                }

                ProfileNotice {
                    visible: page.state_ === "offline"
                    iconName: page.tooOld ? "download" : page.arriving ? "user-round" : "wifi-off"
                    title: page.off ? qsTr("Your Portal account is off") : page.tooOld ? qsTranslate("FriendsPage", "Update Portal") : page.arriving ? qsTranslate("FriendsPage", "Signing in to Portal") : qsTr("Portal can't be reached right now")
                    detail: page.off ? (page.own ? qsTr("What is here comes from this PC, and nobody else can see it.") : qsTr("Turn it on to see other people's profiles."))
                          : page.tooOld ? Together.problem
                          : page.shown && page.answer.at > 0 ? qsTr("This is how it looked %1.").arg(Social.ago(page.answer.at)) : qsTr("The rest of the profile loads when Portal can be reached again.")
                    actionText: page.off ? qsTr("Open Settings") : page.tooOld ? qsTranslate("FriendsPage", "Check for updates") : qsTr("Try again")
                    busy: page.arriving && !page.tooOld
                    onActed: {
                        if (page.off)
                            page.navigate("settings", { section: "portal" })
                        else if (page.tooOld)
                            Settings.checkForUpdates()
                        else if (!People.available)
                            Together.retry()    // nobody can be asked before Portal has signed in; the page fills in by itself then
                        else if (page.own)
                            People.loadMine()
                        else
                            People.refresh(page.personId)
                    }
                }
                ProfileNotice {
                    visible: page.state_ === "failed"
                    iconName: "circle-alert"
                    title: qsTr("The profile could not be opened")
                    detail: page.answer.message || ""
                    actionText: qsTr("Try again")
                    onActed: page.own ? People.loadMine() : People.refresh(page.personId)
                }
                // Once, before the first of it goes to anybody.
                Rectangle {
                    visible: page.own && page.seenAs === "self" && People.life.tell === true
                    width: parent.width
                    height: visible ? tellWords.implicitHeight + 36 : 0
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.line

                    Column {
                        id: tellWords
                        x: 20
                        y: 18
                        width: parent.width - 40
                        spacing: 4

                        Label { text: qsTr("Show this page to your friends?"); role: "title"; width: parent.width }
                        Label {
                            width: Math.min(parent.width, 680)
                            text: (People.life.kept === false ? qsTr("They would see what you wrote, your badges and the friends you share.")
                                                              : qsTr("They would see what you wrote, your hours, statistics and packs, your badges and the friends you share."))
                                  + " " + qsTr("Other people can't see it unless you allow it. You can change this any time.") + " " + qsTr("Your badges, previous names, skins and capes are always public.")
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.25
                            bottomPadding: 10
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
                                text: qsTr("Choose who sees it")
                                onClicked: page.openPrivacy()
                            }
                        }
                    }
                }
                // The page is full, but only here: somebody else would find it empty.
                ProfileNotice {
                    visible: page.own && page.seenAs === "self" && page.mine.state === "ready" && People.life.kept === false
                    iconName: "chart-column"
                    title: qsTr("Only you see your hours and statistics")
                    detail: qsTr("Your play statistics aren't saved to your account, so other people can't see them. You can turn that on in Settings.")
                    actionText: qsTr("Open Settings")
                    onActed: page.navigate("settings", { section: "portal", query: qsTr("Keep my play statistics") })
                }
                ProfileNotice {
                    visible: page.own && page.mine.wordsHidden === true && page.seenAs === "self"
                    tone: "warning"
                    iconName: "flag"
                    title: qsTr("What you wrote is not shown for now")
                    detail: qsTr("Several players reported it. It stays hidden until Portal staff have checked it, even if you change it.")
                }

                // Not in yet: the shapes it will have.
                Column {
                    visible: page.loading
                    width: parent.width
                    spacing: 16
                    Skeleton { width: Math.min(420, parent.width); height: 24 }
                    Skeleton { width: Math.min(560, parent.width); height: 180 }
                }
            }

            // What they have made of Minecraft, and beside it who is around them: friends, links and comments. In a narrow
            // window it all stands under each other.
            Item {
                id: lower
                readonly property bool company: page.place === "overview" && (body.wide && besideFacts.any || besideNames.here || guestBook.present)
                readonly property bool two: body.wide && company
                readonly property int sideWidth: 320
                readonly property int gap: 44
                readonly property int from: page.place === "overview" ? 36 : 26
                width: parent.width
                height: two ? Math.max(parts.height, from + beside.height) : company ? beside.y + beside.height : parts.height

                Column {
                    id: parts
                    width: lower.two ? parent.width - lower.sideWidth - lower.gap : parent.width
                    topPadding: lower.from
                    spacing: 44

                    // Nothing to see, said the same way whatever the reason.
                    Column {
                        visible: page.place === "overview" && !page.loading && page.state_ === "ready" && (!page.shown || page.bare && !page.own)
                        width: parent.width
                        spacing: 4

                        Label {
                            visible: !page.dressed || page.isFriend
                            text: page.isFriend ? qsTr("Nothing here for friends yet") : qsTr("Nothing public on Portal")
                            role: "heading"
                        }
                        Label {
                            width: Math.min(parent.width, 460)
                            visible: !page.isFriend
                            text: page.dressed && page.badges.length > 0 ? qsTr("The rest of this profile is private. Their skins, capes and names are in the wardrobe.")
                                : page.dressed ? qsTr("They either don't use Portal or keep the rest of their profile private. Their skins, capes and names are in the wardrobe.")
                                               : qsTr("They either don't use Portal or keep their profile private. You can still see their skin, cape and names.")
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                            lineHeight: 1.25
                        }
                    }

                    // ---- The wardrobe

                    Loader {
                        id: wardrobe
                        objectName: "personWardrobe"
                        active: page.place === "wardrobe"
                        visible: active
                        width: parent.width
                        height: item ? item.implicitHeight : 0
                        sourceComponent: ProfileWardrobe {
                            page: here
                            player: here.seen
                            looks: here.looks
                            scrolled: side.contentY - lower.y - wardrobe.y
                            roomHigh: side.height
                        }
                        onLoaded: page.placeLook()
                    }

                    // ---- What they think of what they played

                    Loader {
                        objectName: "personReviews"
                        active: page.place === "reviews"
                        visible: active
                        width: parent.width
                        height: item ? item.implicitHeight : 0
                        sourceComponent: PersonReviews {
                            personId: page.personId
                            own: page.own && page.seenAs === "self"
                            most: 30
                            title: {
                                const yes = page.recommended.length
                                const no = page.reviewed.length - yes
                                return no === 0 ? qsTr("Recommends %1").arg(yes) : yes === 0 ? qsTr("Doesn't recommend %1").arg(no) : qsTr("Recommends %1, doesn't recommend %2").arg(yes).arg(no)
                            }
                            onOpened: hit => page.navigate("discover", { projectId: hit.id, type: hit.type })
                            // It is written on the project's own page, which opens with the words in the field.
                            onChangeRequested: review => {
                                // What they had begun to change and not saved yet is still there.
                                if (Reviews.draft(review.hit.id).editing !== true)
                                    Reviews.setDraft(review.hit.id, { answer: review.answer, tags: review.tags || [], audience: review.audience || "friends", words: review.words || "", editing: true })
                                Reviews.editAsked(review.hit.id)
                                page.navigate("discover", { projectId: review.hit.id, type: review.hit.type, projectTab: "reviews" })
                            }
                        }
                    }

                    // ---- What they play: a line of it at first, all of it in its own place

                    ProfileSection {
                        visible: (page.place === "overview" || page.place === "played") && page.packs.length > 0
                        title: qsTr("Most played")
                        action: page.place === "overview" && page.packs.length > packGrid.columns ? qsTr("Show all") : ""
                        onActed: page.openPlace("played")

                        Grid {
                            id: packGrid
                            width: parent.width
                            columns: width >= 620 ? 3 : 2
                            columnSpacing: 18
                            rowSpacing: 22

                            Repeater {
                                // One row of them.
                                model: page.packs.slice(0, packGrid.columns)

                                ProfilePackCard {
                                    required property var modelData
                                    required property int index
                                    objectName: "personPack-" + index
                                    width: Math.floor((packGrid.width - (packGrid.columns - 1) * packGrid.columnSpacing) / packGrid.columns)
                                    pack: modelData
                                    pinned: !!page.facts.pins && page.facts.pins.pack === modelData.key
                                    onOpened: page.openPack(modelData.key)
                                }
                            }
                        }
                        Item { width: 1; height: 26; visible: packRows.visible }
                        Grid {
                            id: packRows
                            readonly property real most: page.packs.reduce((most, pack) => Math.max(most, pack.seconds || 0), 0)
                            visible: page.place === "played" && page.packs.length > packGrid.columns
                            width: parent.width
                            columns: width >= 860 ? 2 : 1
                            columnSpacing: 12
                            rowSpacing: 12

                            Repeater {
                                model: packRows.visible ? page.packs.slice(packGrid.columns) : []

                                ProfilePackRow {
                                    required property var modelData
                                    required property int index
                                    objectName: "personPack-" + (index + packGrid.columns)
                                    width: Math.floor((packRows.width - (packRows.columns - 1) * packRows.columnSpacing) / packRows.columns)
                                    pack: modelData
                                    most: packRows.most
                                    onOpened: page.openPack(modelData.key)
                                }
                            }
                        }
                    }

                    // ---- A life in Minecraft: the short of it at first, all of it in its own place

                    ProfileSection {
                        id: measures
                        readonly property bool brief: page.place === "overview"
                        visible: brief ? page.life !== null || page.traits.length > 0 : page.place === "statistics" && page.measured
                        title: qsTr("Statistics")
                        named: brief
                        action: brief ? qsTr("Show all") : ""
                        onActed: page.openPlace("statistics")

                        Row {
                            visible: page.life !== null
                            height: measures.brief ? 62 : 84
                            spacing: 12

                            Label {
                                id: bigHours
                                anchors.bottom: parent.bottom
                                text: page.life ? PeopleWords.hours(page.life.total) : ""
                                role: "hero"
                                font.pixelSize: measures.brief ? 54 : 74
                                tabular: true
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
                            topPadding: 4
                            text: !page.split ? "" : page.life.since > 0 ? qsTr("%1 since %3, %2 from before or elsewhere").arg(PeopleWords.hours(page.split.dated)).arg(PeopleWords.hours(page.split.before)).arg(PeopleWords.month(page.life.since))
                                 : qsTr("%1 with a date, %2 from before or elsewhere").arg(PeopleWords.hours(page.split.dated)).arg(PeopleWords.hours(page.split.before))
                            color: Theme.textMuted
                        }

                        // What they did most of. In full it stands with everything else that is counted.
                        Item { width: 1; height: 22; visible: traitGrid.visible && page.life !== null }
                        Grid {
                            id: traitGrid
                            objectName: "personTraits"
                            visible: page.traits.length > 0 && (measures.brief || page.counts.length === 0)
                            width: parent.width
                            columns: width >= 760 ? 4 : 2
                            columnSpacing: 28
                            rowSpacing: 22

                            Repeater {
                                model: page.traits

                                Column {
                                    id: trait
                                    required property var modelData
                                    width: Math.floor((traitGrid.width - (traitGrid.columns - 1) * 28) / traitGrid.columns)
                                    spacing: 1

                                    Accessible.role: Accessible.StaticText
                                    Accessible.name: trait.modelData.number + " " + trait.modelData.label + ". " + trait.modelData.like

                                    Label {
                                        width: parent.width
                                        text: trait.modelData.number
                                        role: "hero"
                                        font.capitalization: Font.MixedCase
                                        font.pixelSize: 30
                                        fontSizeMode: Text.HorizontalFit
                                        minimumPixelSize: 18
                                        tabular: true
                                    }
                                    Label {
                                        width: parent.width
                                        text: trait.modelData.label
                                        color: Theme.textMuted
                                    }
                                }
                            }
                        }

                        Item { width: 1; height: 20; visible: lifeLine.visible }
                        LifeLine {
                            id: lifeLine
                            objectName: "personLifeLine"
                            width: parent.width
                            barsHeight: 170
                            visible: !measures.brief && any
                            years: page.life && page.life.years ? page.life.years : ({})
                            months: page.life && page.life.months ? page.life.months : ({})
                            since: page.life && page.life.since ? page.life.since : 0
                        }
                        Item { width: 1; height: 38; visible: lifeCounts.visible && (lifeLine.visible || page.life !== null) }
                        LifeCounts {
                            id: lifeCounts
                            objectName: "personCounts"
                            width: parent.width
                            visible: !measures.brief && page.counts.length > 0
                            groups: page.counts
                        }
                    }

                    // ---- What they would tell a friend to play

                    PersonRecommends {
                        readonly property bool here: page.place === "overview" && shown.length > 0
                        visible: here
                        personId: page.personId
                        rows: page.reviewed
                        action: page.reviewed.length > shown.length ? qsTr("All reviews") : ""
                        onActed: page.openPlace("reviews")
                        onOpened: hit => page.navigate("discover", { projectId: hit.id, type: hit.type })
                    }

                    // ---- What they put together for Discover

                    PersonCollections {
                        objectName: "personCollections"
                        readonly property bool here: page.place === "overview" && all.length > 0
                        visible: here
                        personId: People.available ? page.personId : ""
                        name: page.name
                        onOpened: collection => page.navigate("discover", { type: collection.kind || "modpack", place: { kind: "collection", id: collection.id, known: collection, from: "person" } })
                    }

                    Label {
                        visible: page.place === "overview" && !page.own && page.facts.at > 0
                        width: parent.width
                        text: qsTr("Last updated %1").arg(PeopleWords.dayAgo(page.facts.at || 0))
                        role: "small"
                        color: Theme.textMuted
                    }
                }
                Column {
                    id: beside
                    visible: lower.company
                    x: lower.two ? parent.width - width : 0
                    y: lower.two ? lower.from : parts.height + (parts.height > parts.topPadding ? 44 : 0)
                    width: lower.two ? lower.sideWidth : parent.width
                    spacing: 32

                    ProfileFacts {
                        id: besideFacts
                        visible: body.wide && any
                        width: parent.width
                        profile: page.told
                        lists: page.openLists
                        onListRequested: list => page.openFollows(list)
                        onCopyRequested: text => player.copy(text)
                    }
                    // ---- What they were called before

                    ProfileNames {
                        id: besideNames
                        objectName: "personNames"
                        readonly property bool here: page.place === "overview" && earlier > 0
                        visible: here
                        few: 5
                        own: page.own
                        player: page.seen
                        said: page.names
                        told: page.heard
                        current: page.name
                        since: page.facts.nameSince || 0
                        action: earlier > few ? qsTr("Show all") : ""
                        onActed: page.showNames()
                    }
                    // ---- What friends left here

                    ProfileGuests {
                        id: guestBook
                        objectName: "personGuests"
                        // Looked at as somebody else, they are there when that one may read them.
                        readonly property bool forThem: page.seenAs === "self" || page.who.guests === "everyone" || page.seenAs === "friend" && page.who.guests === "friends"
                        readonly property bool present: forThem && said.state === "ready" && open && (lines.length > 0 || mayWrite || page.own && page.seenAs === "self")
                        visible: page.place === "overview" && present
                        page: here
                        onVisibleChanged: if (visible && page.bookAsked) Qt.callLater(page.toBook)
                        onBrought: item => page.bring(item)
                        inSight: visible && side.contentY + side.height > lower.y + beside.y + y + 80
                    }
                }
            }
        }
    }

    // ---- Top bar: the page goes on under it

    Item {
        id: bar
        width: parent.width
        height: 58
        visible: !page.versus

        Rectangle {
            width: parent.width - 1
            height: parent.height + 18
            visible: opacity > 0
            opacity: Math.min(1, side.contentY / 40)
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.window }
                GradientStop { position: 0.72; color: Theme.window }
                GradientStop { position: 1; color: Theme.alpha(Theme.window, 0) }
            }
        }
        Button {
            id: back
            objectName: "personBack"
            x: Math.max(4, body.x - 12)
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            iconName: "arrow-left"
            text: qsTr("Back")
            onClicked: page.closeRequested()
        }
        Row {
            visible: page.own && !page.editing && page.mine.state === "ready" && People.available
            anchors.right: parent.right
            anchors.rightMargin: body.x
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: !page.narrow
                text: qsTr("View as")
                color: Theme.textMuted
            }
            Segmented {
                objectName: "personSeenAs"
                value: page.seenAs
                options: [
                    { value: "self", label: qsTr("You") },
                    { value: "friend", label: qsTr("A friend") },
                    { value: "everyone", label: qsTr("Everyone") }
                ]
                onPicked: v => page.seenAs = v
            }
        }
    }

    // ---- While you pick a background further down than the card: a strip of the card, so you see what you pick

    Rectangle {
        id: strip
        objectName: "personStrip"
        readonly property bool wanted: page.editing && !page.versus && side.contentY > banner.y + banner.height - bar.height - 90
        visible: opacity > 0
        opacity: wanted ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        y: bar.height - 4
        width: parent.width - 1
        height: 96
        color: Theme.window
        Accessible.ignored: true

        HomeArt {
            id: stripArt
            x: body.x
            width: body.width
            height: 84
            source: banner.picture
            radius: Theme.radiusLg
            zoom: 1
            scrim: 0
            side: 0
            focusY: 0.4
        }
        Rectangle {
            anchors.fill: stripArt
            radius: stripArt.radius
            opacity: banner.shadeOver
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.alpha(banner.shade, 0.86) }
                GradientStop { position: 0.4; color: Theme.alpha(banner.shade, 0.6) }
                GradientStop { position: 0.7; color: Theme.alpha(banner.shade, 0) }
            }
        }
        Label {
            id: stripName
            x: body.x + 18
            width: Math.min(implicitWidth, body.width - 36)
            anchors.verticalCenter: stripArt.verticalCenter
            text: page.name
            role: "hero"
            font.capitalization: Font.MixedCase
            font.pixelSize: 38
            color: Theme.onArt
        }
    }

    // ---- What was typed, and the two things to do with it

    Rectangle {
        id: saveBar
        objectName: "personSaveBar"
        readonly property bool dirty: editor.item !== null && editor.item.dirty
        visible: page.editing && !page.versus
        anchors.bottom: parent.bottom
        width: parent.width
        height: 66
        color: Theme.surface

        Rectangle { width: parent.width; height: 1; color: Theme.line }
        Label {
            x: body.x
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 2 * body.x - saveButtons.width - 16
            text: page.finishing ? qsTr("Saving") : editor.item && editor.item.wrong.length > 0 ? editor.item.wrong : editor.item && editor.item.warning.length > 0 ? editor.item.warning : saveBar.dirty ? qsTr("Not saved yet") : ""
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            color: editor.item && (editor.item.wrong.length > 0 || editor.item.warning.length > 0) ? Theme.danger : Theme.textMuted
        }
        Row {
            id: saveButtons
            anchors.right: parent.right
            anchors.rightMargin: body.x
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Button {
                objectName: "personEditCancel"
                enabled: !page.finishing
                text: qsTr("Cancel")
                onClicked: page.cancel()
            }
            Button {
                objectName: "personEditSave"
                variant: "primary"
                enabled: saveBar.dirty && !page.finishing && People.available && editor.item.wrong.length === 0
                busy: page.finishing
                text: qsTr("Save")
                onClicked: page.save()
            }
        }
    }

    // Whom somebody follows is not on their profile: only their own lists have it.
    // Which of the numbers under the picture open the people behind them. Looked at as somebody else, yours only count.
    readonly property var openLists: own ? (seenAs === "self" && People.available ? ["friends", "followers", "following"] : []) : (facts.lists || []).filter(list => list !== "following")
    function openFollows(list) {
        followsLists.build().begin(list)
    }
    function compare() {
        if (comparable)
            versus = true
    }

    // ---- Menus and questions

    LazyMenu {
        id: packPicker
        menu: PackInviteMenu {
            id: packMenu
            personId: page.personId
            onPicked: pack => {
                const id = personId
                privateAsk.ask(pack, () => Sharing.invite(pack, [id]))
            }
        }
    }
    SharePrivateAsk {
        id: privateAsk
    }
    LazyMenu {
        id: ownWays
        menu: Menu {
            MenuItem {
                objectName: "personAsFriend"
                text: qsTr("View as a friend")
                iconName: "users"
                onTriggered: page.seenAs = "friend"
            }
            MenuItem {
                objectName: "personAsEveryone"
                text: qsTr("View as everyone")
                iconName: "globe"
                onTriggered: page.seenAs = "everyone"
            }
            MenuItem {
                objectName: "personPrivacy"
                text: qsTr("Who sees your profile")
                iconName: "lock"
                onTriggered: page.openPrivacy()
            }
            MenuSeparator {}
            MenuItem {
                text: qsTr("Copy link to your profile")
                iconName: "link"
                onTriggered: page.link()
            }
            MenuItem {
                objectName: "personFollows"
                text: qsTr("Friends and followers")
                iconName: "rss"
                onTriggered: page.openFollows("followers")
            }
        }
    }
    LazyMenu {
        id: moreWays
        menu: Menu {
            id: moreMenu

            MenuItem {
                objectName: "personLink"
                text: qsTr("Copy link to this profile")
                iconName: "link"
                onTriggered: page.link()
            }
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
                text: qsTr("Look up on NameMC")
                iconName: "external-link"
                onTriggered: nameMcAsk.open()
            }
            MenuSeparator {}
            MenuItem {
                objectName: "personReport"
                visible: page.shown && !page.staff && page.written.length > 0
                height: visible ? implicitHeight : 0
                text: qsTr("Report what they wrote...")
                iconName: "flag"
                onTriggered: reportAsk.build().ask()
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

    // Everything of theirs that is their own words, as it is on the page: that is what a report is about.
    readonly property string written: {
        const lines = []
        if ((facts.as || "").length > 0 || (facts.pronouns || "").length > 0)
            lines.push([facts.as || "", facts.pronouns || ""].filter(s => s.length > 0).join(", "))
        if ((facts.words || "").length > 0)
            lines.push("\"" + facts.words + "\"")
        if ((facts.place || "").length > 0)
            lines.push(facts.place)
        for (const link of facts.links || [])
            lines.push(link.site + ": " + link.name)
        return lines.join("\n")
    }

    LazyDialog {
        id: reportAsk
        dialog: Dialog {
            id: reportDialog
            objectName: "reportDialog"
            property string why: "rude"
            // What was read, kept while this is open: they may change it, or be blocked, meanwhile.
            property string said: ""
            property string version: ""
            function ask() {
                said = page.written
                version = page.facts.version || ""
                why = "rude"
                open()
            }
            title: qsTr("Report what %1 wrote").arg(page.name)
            subtitle: said
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: [
                        { value: "rude", label: qsTr("It is mean or hateful") },
                        { value: "sexual", label: qsTr("It is sexual") },
                        { value: "private", label: qsTr("It gives away something private") },
                        { value: "pretending", label: qsTr("It pretends to be someone else") },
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
                        People.report(page.personId, reportDialog.why, reportDialog.version)
                        reportDialog.close()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: followsLists
        dialog: FollowsDialog {
            personId: page.personId
            personName: page.name
            own: page.own
            lists: page.openLists
            onChooseRequested: page.openPrivacy()
        }
    }
    LazyDialog {
        id: nameMcAsk
        dialog: Dialog {
            id: nameMcDialog
            title: qsTr("Open NameMC?")
            subtitle: qsTr("NameMC is another site that keeps old names, skins and capes of Minecraft players. It opens in your browser and can see that someone looked up %1.").arg(page.name)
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
            subtitle: qsTr("You'll stop seeing each other online and can't compare anymore. Packs you share with them stay shared. Comments you left on each other's profiles are deleted. You can press Undo on the message that appears. After that, you'd have to send them a new friend request.")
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
            subtitle: qsTr("They're removed from your friends list. They can't send you requests, follow you, compare with you, see your profile or read your reviews, and you won't see theirs. Comments you left on each other's profiles are deleted. They aren't told.")
                      + (open_ ? "\n\n" + qsTr("Parts of your profile are open to everyone, so they could still see those with a second account.") : "")
                      + "\n\n" + qsTr("Your badges, previous names, skins and capes stay public.")
            property bool reports: false
            onAboutToShow: {
                reports = false
                if (!page.mine.who)
                    People.loadMine()
            }
            Button {
                objectName: "personBlockReport"
                visible: !page.staff && page.written.length > 0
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
