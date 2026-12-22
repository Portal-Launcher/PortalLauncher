import QtQuick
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
    readonly property bool narrow: width < 860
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
        return mine
    }
    readonly property var facts: answer.profile || ({})
    readonly property string state_: answer.state || "loading"
    readonly property bool shown: facts.shown === true
    readonly property bool loading: state_ === "loading" && !shown
    readonly property var friend: own ? null : Friends.all.length >= 0 ? Friends.byId(personId) : null
    readonly property bool isFriend: friend !== null
    readonly property bool blocked: !own && Together.blocked.some(b => (b.userId || b.id) === personId)
    readonly property bool asked: !own && Friends.outgoing.some(r => r.userId === personId)
    readonly property bool asks: !own && Friends.requests.some(r => r.userId === personId)
    readonly property string name: facts.name || (friend ? friend.name : "") || player.name || personName
    readonly property var badges: facts.badges || []
    readonly property var who: mine.who || ({})
    readonly property bool stranger: !own && !isFriend || seenAs === "everyone"
    readonly property string comparing: People.compares.length >= 0 ? People.comparing(personId) : ""

    readonly property var life: facts.hours || null
    readonly property var traits: (facts.best || []).map(b => PeopleWords.trait(b.key, b.n)).filter(t => t !== null)
    readonly property var firsts: facts.firsts || []
    readonly property var packs: facts.packs || []
    readonly property var capes: {
        const all = (facts.capes || []).slice()
        const pinned = facts.pins ? facts.pins.cape : ""
        return all.sort((a, b) => (b.hash === pinned) - (a.hash === pinned))
    }
    readonly property var names: facts.names || []
    readonly property var mutual: facts.friends || []
    readonly property var shared: isFriend ? Sharing.packs.filter(p => p.ownerId === personId || p.members.some(m => m.userId === personId)) : []
    readonly property bool bare: shown && !life && traits.length === 0 && firsts.length === 0 && packs.length === 0 && capes.length === 0

    // ---- The light of the page, out of the colours of their skin

    readonly property var light: player.wearing.file ? (People.light ? People.light(player.wearing.file) : ({})) : ({})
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
        everyoneDialog.parts = parts
        everyoneDialog.about = about
        everyoneDialog.open()
    }
    function openPack(key) {
        const known = People.pack(key)
        if (known.state !== "ready")
            return
        page.navigate("discover", { projectId: key.startsWith("curseforge:") ? "cf:" + key.slice(11) : key.slice(9), type: "modpack" })
    }
    function edit(on) {
        editing = on
        if (on) {
            seenAs = "self"
            Qt.callLater(() => { if (words.item) words.item.take() })
        }
    }

    // For scripted runs.
    function probe() {
        return { person: personId, name: name, state: state_, shown: shown, own: own, friend: isFriend, editing: editing, seenAs: seenAs,
                 badges: badges.map(b => b.id), traits: traits.length, packs: packs.length, capes: capes.length, names: names.length,
                 light: String(keyLight), narrow: narrow, height: Math.round(side.contentHeight) }
    }

    onPersonIdChanged: {
        editing = false
        seenAs = "self"
        capeOn = ""
        skinOn = null
        side.contentY = 0
        if (own)
            People.loadMine()
    }
    Component.onCompleted: {
        page.forceActiveFocus()
        reveal = 1
    }
    // Opened: `byKey` shows where the keyboard is, `toCompare` came from somebody's question.
    function arrive(byKey, toCompare) {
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
        onWheel: wheel => wheel.accepted = true
    }

    // ---- The figure, in their light. Behind everything: it has the whole height of the page and no frame.

    ProfileFigureLit {
        id: figure
        width: page.narrow ? page.width : Math.round(Math.max(330, Math.min(560, page.width * 0.4)))
        height: page.narrow ? 300 : page.height
        y: page.narrow ? 40 - Math.min(side.contentY, 340) : 0
        opacity: page.narrow ? Math.max(0, 1 - side.contentY / 240) : 1
        player: player
        name: page.name
        keyLight: page.keyLight
        fillLight: page.fillLight
        skinOn: page.skinOn
        capeFile: page.capeOn.length > 0 && People.revision >= 0 ? People.cape(page.capeOn)
                : page.facts.pins && page.facts.pins.cape && People.revision >= 0 ? People.cape(page.facts.pins.cape) : ""
        capePicked: page.capeOn.length > 0
    }

    // The floor they stand on has no end: it runs out into the page.
    Rectangle {
        visible: !page.narrow
        x: figure.width - width
        width: Math.round(figure.width * 0.42)
        height: figure.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.window, 0) }
            GradientStop { position: 0.45; color: Theme.alpha(Theme.window, 0.42) }
            GradientStop { position: 0.8; color: Theme.alpha(Theme.window, 0.9) }
            GradientStop { position: 1; color: Theme.window }
        }
    }
    Rectangle {
        y: figure.y + figure.height - height
        width: figure.width
        height: page.narrow ? 120 : 90
        opacity: figure.opacity
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.alpha(Theme.window, 0) }
            GradientStop { position: 1; color: Theme.alpha(Theme.window, page.narrow ? 1 : 0.7) }
        }
    }

    // ---- Top bar

    Item {
        id: bar
        width: parent.width
        height: 60
        z: 3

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
                    { value: "everyone", label: qsTr("Anybody") }
                ]
                onPicked: v => page.seenAs = v
            }
            Button {
                objectName: "personEdit"
                visible: page.own && People.available
                variant: page.editing ? "primary" : "secondary"
                iconName: page.editing ? "check" : "pencil"
                text: page.editing ? qsTr("Done") : qsTr("Edit")
                onClicked: page.edit(!page.editing)
            }
        }
    }

    // ---- Everything else

    Flickable {
        id: side
        objectName: "personSide"
        x: page.narrow ? page.gutter : figure.width + 12
        y: page.narrow ? 0 : bar.height
        width: Math.max(0, page.width - x - page.gutter + 14)
        height: page.height - y
        contentHeight: body.height + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        SmoothWheel { flickable: side }
        ScrollBar.vertical: ScrollBar {}

        Column {
            id: body
            width: Math.min(860, side.width - 14)
            spacing: 0
            transform: Translate { y: Theme.reduceMotion ? 0 : (1 - page.reveal) * 14 }

            Item { width: 1; height: page.narrow ? 330 : Math.max(4, Math.min(64, page.height * 0.06)) }

            // The name as large as the page has, the badges beside it as things.
            Item {
                width: parent.width
                height: 70

                Label {
                    id: heroName
                    objectName: "personName"
                    anchors.bottom: parent.bottom
                    // Its own width at full size, or what the badges leave of the row.
                    width: Math.min(nameSize.advanceWidth(page.name.toUpperCase()) + page.name.length * 0.5 + 6, parent.width - (worn.width > 0 ? worn.width + 18 : 0))
                    height: 70
                    text: page.name
                    role: "hero"
                    font.pixelSize: 64
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 26
                    verticalAlignment: Text.AlignBottom
                    Accessible.role: Accessible.Heading
                }
                FontMetrics {
                    id: nameSize
                    font.family: Theme.fontDisplay
                    font.pixelSize: 64
                }
                Row {
                    id: worn
                    anchors.left: heroName.right
                    anchors.leftMargin: 18
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    spacing: 4

                    Repeater {
                        model: page.badges

                        BadgeObject {
                            required property var modelData
                            objectName: "badge-" + modelData.id
                            badge: modelData.id
                            at: modelData.at || 0
                            size: 60
                            tone: page.keyLight
                        }
                    }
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

                Rectangle {
                    visible: page.friend !== null && page.friend.presence !== "offline" && Friends.presenceKnown
                    width: 8
                    height: 8
                    radius: 4
                    color: Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: standing
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - 16)
                    color: Theme.textMuted
                    text: {
                        if (page.own)
                            return page.seenAs === "friend" ? qsTr("What a friend sees") : page.seenAs === "everyone" ? qsTr("What anybody on Portal sees") : ""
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
                    objectName: "personAdd"
                    visible: !page.isFriend && !page.asks && !page.blocked && page.name.length > 0
                    variant: "primary"
                    iconName: page.asked ? "clock" : "user-plus"
                    enabled: !page.asked
                    text: page.asked ? qsTr("Asked") : qsTr("Add friend")
                    onClicked: Friends.add(page.name, page.personId)
                }
                Button {
                    objectName: "personFollow"
                    // Only of somebody who made something public: following shows that and nothing else.
                    visible: !page.isFriend && !page.blocked && (page.facts.follows === true || page.facts.mayFollow === true)
                    iconName: page.facts.follows === true ? "check" : "rss"
                    text: page.facts.follows === true ? qsTr("Following") : qsTr("Follow")
                    tip: page.facts.follows === true ? qsTr("Stop following") : qsTr("Their public reviews come first for you. They can see that you follow them.")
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
                    onClicked: packMenu.popup(packButton, 0, packButton.height + 4)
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
                    onClicked: moreMenu.popup(moreButton, 0, moreButton.height + 6)
                }
            }

            Item { width: 1; height: 26 }

            ProfileNotice {
                visible: !page.own && page.state_ === "offline" || page.own && page.state_ === "offline"
                iconName: "wifi-off"
                title: qsTr("Portal can't be reached right now")
                detail: page.shown && page.answer.at > 0 ? qsTr("This is what it showed %1.").arg(Social.ago(page.answer.at)) : qsTr("The rest of the profile shows once it answers.")
                actionText: qsTr("Try again")
                onActed: page.own ? People.loadMine() : People.refresh(page.personId)
            }
            ProfileNotice {
                visible: page.state_ === "failed"
                iconName: "circle-alert"
                title: qsTr("The profile could not be opened")
                detail: page.answer.message || ""
                actionText: qsTr("Try again")
                onActed: page.own ? People.loadMine() : People.refresh(page.personId)
            }
            ProfileNotice {
                visible: page.own && page.mine.wordsHidden === true && page.seenAs === "self"
                tone: "warning"
                iconName: "flag"
                title: qsTr("Your line is not shown for now")
                detail: qsTr("Several players reported it, so somebody at Portal reads it first. Nobody else sees it until then. Writing another one does not change that.")
            }
            Item { width: 1; height: visible ? 18 : 0; visible: page.state_ === "offline" || page.state_ === "failed" }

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
                visible: !page.loading && page.state_ === "ready" && (!page.shown || page.bare && !page.own && page.mutual.length === 0 && page.names.length === 0)
                width: parent.width
                spacing: 4

                Label {
                    text: page.isFriend ? qsTr("Nothing on their profile yet") : qsTr("Nothing to see here")
                    role: "title"
                }
                Label {
                    width: Math.min(parent.width, 460)
                    text: page.isFriend ? qsTr("What they show friends appears here on its own once they have played with statistics on.")
                                        : qsTr("Players choose who sees their profile. Friends usually see more.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
                Item { width: 1; height: 18 }
            }

            // The one choice in front of the eight.
            ProfileAudience {
                visible: page.editing
                width: parent.width
                page: page
                height: visible ? implicitHeight : 0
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
                    height: 84
                    spacing: 12

                    Label {
                        id: bigHours
                        anchors.bottom: parent.bottom
                        text: page.life ? PeopleWords.hours(page.life.total) : ""
                        role: "hero"
                        font.pixelSize: 80
                        tabular: true
                        color: page.tone
                    }
                    Column {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 12
                        spacing: 1

                        Label { text: qsTr("hours") ; role: "heading" }
                        Label {
                            text: page.life && page.life.since > 0 ? qsTr("Since %1").arg(PeopleWords.month(page.life.since)) : ""
                            color: Theme.textMuted
                        }
                    }
                }
                Label {
                    visible: page.life === null && page.firsts.length === 0
                    width: parent.width
                    text: qsTr("Your hours show here once Portal has counted some.")
                    color: Theme.textDim
                }
                Item { width: 1; height: 18; visible: lifeLine.visible }
                LifeLine {
                    id: lifeLine
                    objectName: "personLifeLine"
                    width: parent.width
                    visible: page.life !== null && page.life.years !== undefined || page.firsts.length > 0
                    years: page.life && page.life.years ? page.life.years : ({})
                    since: page.life && page.life.since ? page.life.since : 0
                    firsts: page.firsts
                    tone: page.tone
                    toneDeep: page.fillLight
                    byMonth: page.stranger
                }
                Item { width: 1; height: 30 }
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
                        model: page.traits.slice(0, 4)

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
                Item { width: 1; height: 32 }
            }

            // ---- What they play

            ProfileSection {
                visible: page.packs.length > 0 || page.editing
                title: qsTr("Packs")
                part: "packs"
                about: qsTr("which packs you play")
                page: page

                Grid {
                    id: packGrid
                    width: parent.width
                    columns: width > 520 ? 2 : 1
                    columnSpacing: 28
                    rowSpacing: 4

                    Repeater {
                        model: page.packs.slice(0, 6)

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
                Label {
                    visible: page.packs.length === 0
                    text: qsTr("Packs from Modrinth and CurseForge that you have played for an hour show here.")
                    width: parent.width
                    color: Theme.textDim
                }
                Item { width: 1; height: 30 }
            }

            // ---- The two of you

            ProfileSection {
                visible: page.isFriend || page.mutual.length > 0 || page.editing
                title: page.own ? qsTr("Friends in common") : page.isFriend ? qsTr("The two of you") : qsTr("Friends in common")
                part: "friends"
                about: qsTr("friends you have in common")
                page: page

                Grid {
                    visible: page.isFriend
                    width: parent.width
                    columns: 3
                    columnSpacing: 20

                    ProfileFact {
                        label: qsTr("Friends since")
                        value: (page.facts.friendsSince || (page.friend ? page.friend.friendSince : 0)) > 0 ? Social.day(page.facts.friendsSince || page.friend.friendSince) : qsTr("Not said")
                    }
                    ProfileFact {
                        label: qsTr("Last played together")
                        value: player.met.length > 0 ? Social.ago(player.met[0].last) : qsTr("Not yet")
                        detail: player.met.length > 0 ? qsTr("In %1").arg(player.met[0].instance) : ""
                    }
                    ProfileFact {
                        label: qsTr("Packs you share")
                        value: page.shared.length === 0 ? qsTr("None yet") : String(page.shared.length)
                        detail: page.shared.map(p => p.name).join(", ")
                    }
                }
                Item { width: 1; height: 16; visible: page.isFriend && page.mutual.length > 0 }
                Label {
                    visible: page.isFriend && page.mutual.length > 0
                    text: page.mutual.length === 1 ? qsTr("One friend in common") : qsTr("%1 friends in common").arg(page.mutual.length)
                    role: "small"
                    color: Theme.textDim
                    bottomPadding: 4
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
                Label {
                    visible: page.own
                    width: parent.width
                    text: qsTr("Somebody who looks at your profile sees which of their own friends are yours too, if those friends allow it. Nobody sees the rest of your list.")
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
                Item { width: 1; height: 30 }
            }

            // ---- Capes

            ProfileSection {
                visible: page.capes.length > 0 || page.editing
                title: qsTr("Capes")
                note: page.own && page.seenAs === "self" ? qsTr("Wear a cape once and it joins your profile") : ""
                part: "capes"
                about: qsTr("your capes")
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
                Item { width: 1; height: 30 }
            }

            // ---- Names

            ProfileNames {
                id: nameSection
                page: page
                player: player
                said: page.names
                current: page.name
                visible: page.shown && count > 1 || page.editing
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
                Item { width: 1; height: 30 }
            }

            Label {
                visible: !page.own && page.facts.at > 0
                width: parent.width
                text: qsTr("Last brought up to date %1").arg(PeopleWords.dayAgo(page.facts.at || 0))
                role: "small"
                color: Theme.textDim
            }
        }
    }

    // The list fades out under the bar instead of being cut by it.
    Rectangle {
        x: side.x
        y: side.y
        width: side.width
        height: 20
        visible: !page.narrow
        opacity: Math.min(1, side.contentY / 24)
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.window }
            GradientStop { position: 1; color: Theme.alpha(Theme.window, 0) }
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
            page: page
            width: Math.min(parent ? parent.width : 0, 640)
        }
    }

    function compare() {
        if (comparing === "on")
            compareDialog.show()
        else if (comparing === "asks")
            compareAsk.open()
        else if (comparing === "asked")
            People.compare(personId, name, false)
        else
            compareAsk.open()
    }

    // ---- Menus and questions

    PackInviteMenu {
        id: packMenu
        personId: page.personId
        name: page.name
    }
    Menu {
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
            enabled: !!player.wearing.file && player.wearing.fallback !== true
            text: page.skinOn ? qsTr("Save this skin to your wardrobe") : qsTr("Save their skin to your wardrobe")
            iconName: "shirt"
            onTriggered: page.saveSkin()
        }
        MenuItem {
            text: qsTr("Look up on NameMC")
            iconName: "external-link"
            onTriggered: nameMcDialog.open()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "personReport"
            visible: page.shown && (page.facts.words || "").length > 0
            height: visible ? implicitHeight : 0
            text: qsTr("Report what they wrote...")
            iconName: "flag"
            onTriggered: reportDialog.open()
        }
        MenuItem {
            objectName: "personStopCompare"
            visible: page.comparing === "on"
            height: visible ? implicitHeight : 0
            text: qsTr("Stop comparing")
            iconName: "scale"
            onTriggered: People.compare(page.personId, page.name, false)
        }
        MenuItem {
            objectName: "personBlock"
            visible: !page.blocked
            height: visible ? implicitHeight : 0
            text: qsTr("Block...")
            iconName: "ban"
            destructive: true
            onTriggered: blockDialog.open()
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
            onTriggered: removeDialog.open()
        }
    }

    function saveSkin() {
        const skin = skinOn || player.wearing
        const saved = Wardrobe.addFromFile(skin.file, name)
        // The wardrobe says itself why a file could not go in.
        if (!saved)
            return
        Wardrobe.setArmStyle(saved.id, skin.slim === true)
        App.toast("success", qsTr("Saved %1's skin to your wardrobe").arg(name), qsTr("It is called %1 there, so it stays clear whose design it is.").arg(saved.name || name))
    }

    Dialog {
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
    Dialog {
        id: compareAsk
        objectName: "compareAsk"
        title: page.comparing === "asks" ? qsTr("Compare with %1?").arg(page.name) : qsTr("Ask %1 to compare?").arg(page.name)
        subtitle: qsTr("You both see what each of you is best at and what you did together, also in packs you both play. What you hide from friends stays hidden here too. Either of you can stop it any time, and it is gone for both.")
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
    Dialog {
        id: reportDialog
        objectName: "reportDialog"
        property string why: "rude"
        title: qsTr("Report what %1 wrote").arg(page.name)
        subtitle: "\"" + (page.facts.words || "") + "\""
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
                    People.report(page.personId, reportDialog.why)
                    reportDialog.close()
                }
            }
        ]
    }
    Dialog {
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
    Dialog {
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
    Dialog {
        id: blockDialog
        objectName: "personBlockDialog"
        readonly property bool open_: Object.keys(page.who).some(part => page.who[part] === "everyone")
        title: qsTr("Block %1?").arg(page.name)
        subtitle: qsTr("They come off your friends list. They can no longer send you requests, follow you, compare with you, see your profile or read your reviews, and you do not see theirs. They are not told.")
                  + (open_ ? "\n\n" + qsTr("Parts of your profile are open to everyone, so somebody with a second account could still read those.") : "")
        onAboutToShow: if (!page.mine.who) People.loadMine()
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
                    Together.block(page.personId, page.name)
                    blockDialog.close()
                }
            }
        ]
    }
    CompareSheet {
        id: compareDialog
        page: page
        them: page.name
    }

    Connections {
        target: People
        function onRefused(message) {
            App.toast("error", qsTr("That was not saved"), message)
        }
    }
}
