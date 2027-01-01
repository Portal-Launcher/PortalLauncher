import QtQuick
import Portal
import Portal.Backend
import ".."
import "../../people"
import "../../Format.js" as Format
import "../DiscoverUtil.js" as Util
import "StoreCovers.js" as Covers

// A page behind the front page: one creator's work, one collection, all of them, everything in a section, or the
// creators somebody follows. All are a heading and a grid; what differs is who says what is in it.
//
// `place` is { kind: "creator", creator: { key, name, face } }, { kind: "collection", id }, { kind: "section", key } or
// { kind: "collections" } or { kind: "creators" }. It holds names, and for a collection what its poster knew (`known`),
// so the way back can bring it up again. `from` says where it was opened, for the words on its button.
FocusScope {
    id: view

    required property Item host
    property var place: ({})

    readonly property string kind: place.kind || ""
    readonly property string type: host.type
    readonly property bool ofCreator: kind === "creator"
    readonly property var maker: ofCreator && Creators.page.key === (place.creator || {}).key ? Creators.page : ofCreator ? place.creator : ({})
    readonly property var collections: {
        if (kind !== "collection" && kind !== "collections" || Storefront.revision < 0)
            return []
        const section = Storefront.page(type).sections.find(s => s.form === "collections")
        return section ? section.items : []
    }
    // One that has its week is on the front page already. Any other is asked for by its ID.
    readonly property var inWeek: kind === "collection" ? collections.find(one => one.id === place.id) || null : null
    // Every other one of its kind, after this week's: Portal's own, then what curators had in the weeks before. A week
    // with a name keeps the page to itself.
    readonly property bool special: week !== null && week.special === true
    readonly property bool lists: kind === "collections" && !special
    // `collected` is read in each of them: `lists` stays as it is when an answer comes, and would not have them ask again.
    readonly property var every: lists && Storefront.collected >= 0 ? Storefront.everyCollection(type) : ({ state: "ready", items: [] })
    readonly property var before: lists && Storefront.collected >= 0 ? Storefront.earlierCollections(type) : ({ state: "ready", items: [] })
    readonly property var asked: kind === "collection" && inWeek === null && Storefront.collected >= 0 ? Storefront.collection(place.id || "") : null
    readonly property var got: inWeek ? inWeek : asked && asked.items.length > 0 ? asked.items[0] : null
    // While it is asked for, the poster it was opened from says what is known already: all of the header.
    readonly property bool comes: kind === "collection" && got === null && (Storefront.state === "loading" || asked !== null && asked.state === "loading")
    readonly property var collection: got ? got : comes && place.known ? place.known : null
    readonly property bool ofCollection: collection !== null
    // How many of them are in an instance already.
    readonly property var rest: ofCollection && collection.rest ? collection.rest : []
    readonly property int have: ofCollection && Discover.revision >= 0 ? hits.filter(h => Util.isHere(Discover.status(h.id, ""))).length + (rest.length > 0 ? Discover.held(rest) : 0) : 0
    // The week it stands in: a special one has a name and a line of its own.
    readonly property var week: {
        const section = Storefront.revision >= 0 ? Storefront.page(type).sections.find(s => s.form === "collections") : undefined
        return section && section.weekly === true ? section : null
    }
    // What of it can go into an instance. A modpack makes its own.
    readonly property var addable: ofCollection ? hits.filter(h => h.type !== "modpack") : []
    readonly property bool addsSome: addable.length > 0 && addable.length < hits.length
    // Whether a modpack is among those that are not here yet is not known.
    readonly property bool addsUnsure: comes && ofCollection && (rest.length > 0 || addsSome)
    // The instances they could go into, the most suitable first, each with how many of them it has.
    readonly property var places: addable.length > 0 && !comes && Discover.revision >= 0 && Library.revision >= 0 ? Favorites.instancesFor(addable, collection.game || "", collection.loader || "") : []
    readonly property var fullest: places.reduce((best, one) => one.has > (best ? best.has : 0) ? one : best, null)
    readonly property bool complete: fullest !== null && fullest.has >= addable.length
    // Nothing they could go into. A data pack goes into a world, which a new instance does not have yet.
    readonly property bool homeless: addable.length > 0 && !comes && !places.some(p => p.fits > 0) && !addable.every(h => h.type === "datapack")
    readonly property bool coverLost: ofCollection && collection.cover ? Storefront.looks >= 0 && Storefront.look(collection.cover).w < 0 : false
    readonly property var whole: kind === "section" && Storefront.revision >= 0 ? Storefront.whole(type, place.key) : ({})
    readonly property var followed: kind === "creators" ? Creators.list : []

    // A creator makes more than one kind of thing: which of them are shown, "" for all.
    property string only: ""
    property string order: "known"
    readonly property var all: ofCreator ? maker.items || [] : kind === "collection" ? (collection ? collection.items : []) : kind === "section" ? whole.items || [] : []
    readonly property var kinds: {
        const out = []
        for (const entry of ofCreator ? all : []) {
            if (out.indexOf(entry.hit.type) < 0)
                out.push(entry.hit.type)
        }
        return out
    }
    readonly property var items: {
        let out = only !== "" ? all.filter(e => e.hit.type === only) : all
        if (ofCreator && order === "latest")
            out = out.slice().sort((a, b) => b.hit.updated - a.hit.updated)
        return out
    }
    readonly property var hits: items.map(e => e.hit)
    // Each of these is a page of its own, not of projects.
    readonly property var panels: {
        if (kind !== "collections")
            return []
        const out = collections.slice()
        for (const one of every.items.concat(before.items)) {
            if (!out.some(o => o.id === one.id))
                out.push(one)
        }
        return out
    }
    // Cards that stand in for the others until they are here: the row is filled, and one more.
    readonly property int awaited: panels.length > 0 && every.state === "loading" ? columns + (columns - panels.length % columns) % columns : 0
    readonly property string title: kind === "collections" ? (special ? week.title : qsTr("Collections")) : ofCreator ? maker.name || "" : kind === "collection" ? (collection ? collection.title : "") : kind === "section" ? whole.title || "" : qsTr("Creators you follow")
    readonly property string about: kind === "collections" ? (special ? week.reason : qsTr("Small collections picked by hand.")) : ofCreator ? maker.about || "" : kind === "collection" ? (collection ? collection.text : "") : kind === "section" ? whole.text || ""
        : qsTr("New releases show up on Discover's front page and in your notifications. Only you can see who you follow.")
    readonly property string state_: {
        if (comes)
            return "loading"
        if (ofCreator)
            return maker.state || "loading"
        if (kind === "creators")
            return followed.length > 0 ? "ready" : "none"
        if (kind === "collections" && panels.length === 0)
            return Storefront.state === "loading" ? "loading" : every.state
        // The page it stood on is still being put together, or no longer has it.
        return all.length > 0 || panels.length > 0 ? "ready" : Storefront.state === "loading" ? "loading" : asked ? asked.state : "gone"
    }

    // A curator's note is up to 140 letters, and is said whole: the cells are as high as the longest one needs.
    readonly property int noteLines: {
        let most = 2
        for (const entry of ofCollection ? items : [])
            // A card without a picture of its own has the icon beside its words (StoreCard.inset).
            most = Math.max(most, Math.ceil(noteSize.advanceWidth(entry.why) * 1.12 / Math.max(120, grid.cellWidth - 18 - 46)))
        return Math.min(6, most)
    }
    FontMetrics {
        id: noteSize
        font: noteFont.font
    }
    Label {
        id: noteFont
        visible: false
        role: "small"
    }

    readonly property int columns: Math.max(1, Math.floor((width - host.gutter + 18) / (kind === "creators" || kind === "collections" ? 340 : 264)))

    // All of a collection is starred as a list of its name, so it can be found, shared and added again as one.
    // Two curators may use the same name for different things.
    readonly property string listName: !ofCollection ? "" : (collection.byId || "") !== "" ? collection.title + " (" + collection.by + ")" : collection.title
    readonly property var starList: ofCollection && Favorites.count >= 0 ? Favorites.lists.find(l => l.name === listName) || null : null
    readonly property bool starred: starList !== null && hits.every(h => Favorites.listsOf(Favorites.keyOf(h)).indexOf(starList.id) >= 0)
    // Pressed again it takes back what it did, and only that: a star that was there before stays.
    function star() {
        if (starred) {
            Favorites.removeList(starList.id, host.starredBy[listName] || [])
            delete host.starredBy[listName]
            return
        }
        const list = starList ? starList.id : Favorites.addList(listName)
        if (list === "")
            return
        host.starredBy[listName] = hits.filter(h => !Favorites.has(h)).map(h => h.id)
        for (const hit of hits)
            Favorites.setInList(hit, list, true)
    }

    function askAgain() {
        Storefront.retryEvery(type)
        Storefront.retryEarlier(type)
    }

    // Where the way back goes, by name.
    readonly property string backTo: {
        switch (place.from) {
        case "favorites": return qsTr("Favorites")
        case "collections": return qsTr("Collections")
        case "creators": return qsTr("Creators you follow")
        case "search": return qsTr("Search")
        case "person":
        case "page": return qsTr("Back")
        }
        return qsTr("For you")
    }

    // Where each page was left, by what it is of.
    readonly property var leftAt: ({})
    property string shown: ""
    property real wanted: -1
    readonly property real scrolled: grid.contentY - grid.originY
    function load() {
        const key = JSON.stringify([place.kind, (place.creator || {}).key, place.id, place.key])
        const fresh = host.placeFresh
        host.placeFresh = false
        // A project lay over it: it is still there.
        if (key === shown && !fresh)
            return
        if (shown !== "")
            leftAt[shown] = { y: scrolled, only: only, order: order }
        shown = key
        const was = fresh ? undefined : leftAt[key]
        only = was ? was.only : ""
        order = was ? was.order : "known"
        wanted = was ? was.y : -1
        // Asked of `place` itself: what is worked out from it may still be about the page before.
        if (place.kind === "creator")
            Creators.open(place.creator)
        else
            Storefront.load(type)
        grid.currentIndex = -1
        grid.positionViewAtBeginning()
        Qt.callLater(goWhereItWas)
    }
    function goWhereItWas() {
        if (wanted < 0 || state_ !== "ready")
            return
        grid.forceLayout()
        grid.contentY = grid.originY + Math.max(0, Math.min(wanted, grid.contentHeight - grid.height + grid.bottomMargin))
        settling.restart()
    }
    // The top of the page finds its height a moment after the cards are in, which moves where the page begins.
    Timer {
        id: settling
        interval: 250
        onTriggered: view.wanted = -1
    }
    Connections {
        target: grid
        function onOriginYChanged() { Qt.callLater(view.goWhereItWas) }
        function onMovementStarted() { view.wanted = -1 }
    }
    onState_Changed: Qt.callLater(goWhereItWas)
    onPlaceChanged: load()
    Component.onCompleted: load()

    function focusFirst() {
        if (grid.count === 0) {
            (grid.headerItem.firstButton || back).forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        grid.currentIndex = Math.max(0, grid.currentIndex)
        grid.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    // The way back stays above the page however far down it is, with what the page is once its name has gone by.
    Item {
        id: bar
        width: parent.width - view.host.gutter
        height: 48
        z: 1

        Button {
            id: back
            objectName: "storePlaceBack"
            x: -8
            anchors.verticalCenter: parent.verticalCenter
            variant: "ghost"
            iconName: "arrow-left"
            text: view.backTo
            Keys.onDownPressed: if (grid.count > 0) view.focusFirst()
            onClicked: view.host.leavePlace()
        }
        Label {
            x: back.x + back.width + 12
            width: parent.width - x
            anchors.verticalCenter: parent.verticalCenter
            opacity: view.scrolled > 120 ? 1 : 0
            text: view.title
            role: "strong"
            elide: Text.ElideRight

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: view.scrolled > 4 ? 1 : 0
        }
    }

    GridView {
        id: grid
        objectName: "storePlace"
        anchors.fill: parent
        anchors.topMargin: bar.height
        focus: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        bottomMargin: 48
        cellWidth: Math.floor((width - view.host.gutter + 18) / view.columns)
        cellHeight: view.kind === "creators" ? 84 : view.kind === "collections" ? 340 + 18 : Math.round((cellWidth - 18) * 9 / 16) + 14 + (view.ofCollection ? 78 + (view.noteLines - 2) * 18 : 96)
        model: view.state_ !== "ready" ? 0 : view.kind === "creators" ? view.followed.length : view.kind === "collections" ? view.panels.length + view.awaited : view.items.length
        currentIndex: -1
        highlightMoveDuration: Theme.fast
        keyNavigationEnabled: true

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel {
            flickable: grid
        }
        Keys.onUpPressed: event => {
            if (currentIndex < view.columns)
                (headerItem.firstButton || back).forceActiveFocus(Qt.BacktabFocusReason)
            else
                event.accepted = false
        }

        header: Item {
            width: grid.width
            height: head.y + head.height + 24
            // What the page is for comes first.
            readonly property Item firstButton: beside(null, 1)
            function beside(from, by) {
                const all = [addAll, make, openIt, starAll, more].filter(b => b.visible && b.enabled)
                return all[all.indexOf(from) + by] || null
            }
            function walk(from, by) {
                const next = beside(from, by)
                if (next)
                    next.forceActiveFocus(Qt.TabFocusReason)
            }

            // It grows as more is known. Whoever is still at the top stays at the top.
            property real was: 0
            onHeightChanged: {
                if (grid.contentY <= 1 - was)
                    Qt.callLater(grid.positionViewAtBeginning)
                was = height
            }

            Column {
                id: head
                y: 8
                width: grid.width - view.host.gutter
                spacing: 18

                Item {
                    width: parent.width
                    // Its room is kept while it is asked for, so nothing jumps when it is here.
                    readonly property bool pictured: view.ofCollection || view.comes
                    height: pictured ? Math.max(260, crown.height + 64) : crown.height

                    // A picture shown whole stands on the right, and the words end before it.
                    readonly property real wordsEnd: coverArt.item && coverArt.item.framed ? Math.max(280, coverArt.item.framedFrom - 24) : width

                    Skeleton {
                        visible: view.comes && !view.ofCollection
                        anchors.fill: parent
                        radius: Theme.radiusLg
                    }
                    // A collection opens with its picture.
                    Loader {
                        id: coverArt
                        anchors.fill: parent
                        active: view.ofCollection
                        sourceComponent: StoreArt {
                            hit: Covers.pictureOf(view.collection, view.coverLost)
                            full: true
                            chosen: (view.collection.cover || "") !== "" && !view.coverLost
                            sideScrim: true
                            footRoom: Theme.controlHeight + 32
                            decodeSize: Qt.size(1920, 1080)
                        }
                    }

                    Row {
                        id: crown
                        x: parent.pictured ? 32 : 0
                        y: parent.pictured ? parent.height - height - 32 : 0
                        width: parent.width - x * 2
                        spacing: 18

                        DiscoverIcon {
                            id: face
                            visible: view.ofCreator
                            anchors.verticalCenter: parent.verticalCenter
                            size: 88
                            corner: 44
                            source: view.maker.face || ""
                            name: view.title
                        }
                        Column {
                            width: parent.width - (face.visible ? face.width + 18 : 0) - tools.width - 18
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Label {
                                width: Math.min(parent.width, crown.parent.wordsEnd - crown.x)
                                text: view.title
                                role: "display"
                                font.pixelSize: 40
                                color: view.ofCollection ? Theme.onArt : Theme.text
                                wrapMode: Text.WordWrap
                                maximumLineCount: view.ofCollection ? 4 : 2
                                lineHeightMode: Text.FixedHeight
                                lineHeight: 46
                                Accessible.role: Accessible.Heading
                            }
                            Row {
                                visible: view.ofCreator && view.maker.site !== undefined
                                spacing: 10
                                DiscoverSourceMark {
                                    anchors.verticalCenter: parent.verticalCenter
                                    source: view.maker.site || "modrinth"
                                    alsoOn: ""
                                    size: 14
                                    labelled: true
                                    labelColor: Theme.textMuted
                                }
                                Label {
                                    visible: view.state_ === "ready"
                                    text: {
                                        let n = 0
                                        for (const entry of view.all)
                                            n += Math.max(0, entry.hit.downloads)
                                        const total = view.maker.total || view.all.length, part = total > view.all.length
                                        return [Format.count(total, qsTr("1 project"), qsTr("%1 projects")), (part ? qsTr("more than %1 downloads") : qsTr("%1 downloads")).arg(Util.shortCount(n))].join(", ")
                                            + (part ? qsTr(". Here are the best known and the latest.") : "")
                                    }
                                    color: Theme.textMuted
                                }
                            }
                            Label {
                                visible: text !== ""
                                width: Math.min(parent.width, view.ofCollection ? Math.min(520, crown.parent.wordsEnd - crown.x) : 720)
                                text: view.about
                                role: view.ofCollection ? "title" : "body"
                                font.weight: Font.Normal
                                color: view.ofCollection ? Theme.onArtMuted : Theme.textMuted
                                wrapMode: Text.WordWrap
                                // What a curator wrote is said whole.
                                maximumLineCount: view.ofCollection ? 1000 : 4
                                lineHeight: 1.3
                            }
                            // Who picked it, how much there is, and how much of it is here already.
                            Flow {
                                visible: view.ofCollection
                                width: Math.min(parent.width, crown.parent.wordsEnd - crown.x)
                                spacing: 18
                                readonly property real line: made.visible ? made.height : count.implicitHeight

                                StoreMaker {
                                    id: made
                                    collection: view.collection
                                    role: "body"
                                    face: true
                                }
                                Label {
                                    id: count
                                    objectName: "collectionCount"
                                    height: parent.line
                                    verticalAlignment: Text.AlignVCenter
                                    text: view.addsUnsure ? "" : Covers.countOf(view.collection)
                                    color: Theme.onArtMuted
                                }
                                Label {
                                    objectName: "collectionHave"
                                    visible: view.have > 0
                                    height: parent.line
                                    verticalAlignment: Text.AlignVCenter
                                    text: view.complete ? qsTr("All %1 are in %2").arg(view.addable.length).arg(view.fullest.name)
                                        : view.fullest !== null && view.fullest.has === view.have ? qsTr("You have %1 of %2, in %3").arg(view.have).arg(view.hits.length + view.rest.length).arg(view.fullest.name)
                                        : qsTr("You have %1 of %2").arg(view.have).arg(view.hits.length + view.rest.length)
                                    color: Theme.onArt
                                }
                            }
                            Item {
                                visible: view.ofCollection
                                width: 1
                                height: 8
                            }
                            Flow {
                                visible: view.ofCollection
                                width: parent.width
                                spacing: 10

                                Button {
                                    id: openIt
                                    objectName: "collectionOpenInstance"
                                    visible: view.complete
                                    variant: "primary"
                                    iconName: "arrow-right"
                                    text: qsTr("Open instance")
                                    onClicked: view.host.openInstance(Library.byId(view.fullest.id))
                                }
                                Button {
                                    id: addAll
                                    objectName: "collectionAdd"
                                    // Not with only the first of them.
                                    enabled: !view.comes
                                    visible: view.addable.length > 0 && !view.homeless
                                    onArt: true
                                    variant: view.addsSome || view.addsUnsure || view.complete ? "secondary" : "primary"
                                    iconName: "plus"
                                    text: view.addsSome && !view.addsUnsure ? qsTr("Add %1 of %2 to an instance").arg(view.addable.length).arg(view.hits.length) : qsTr("Add to an instance")
                                    tip: view.addsSome ? qsTr("Modpacks install as their own instance") : ""
                                    onClicked: view.host.addTogether(view.addable, view.title, view.collection)
                                }
                                Button {
                                    id: make
                                    objectName: "collectionMake"
                                    visible: view.homeless
                                    variant: "primary"
                                    iconName: "plus"
                                    text: qsTr("Make an instance")
                                    tip: qsTr("With all of these in it")
                                    onClicked: view.host.makeWith(view.addable, view.title, view.collection)
                                }
                                Button {
                                    id: starAll
                                    objectName: "collectionStar"
                                    enabled: !view.comes
                                    onArt: true
                                    iconName: view.starred ? "check" : "star"
                                    text: view.starred ? qsTr("In your favorites") : qsTr("Add all to favorites")
                                    tip: view.starred ? qsTr("Take them out again") : qsTr("They become a list called %1").arg(view.listName)
                                    onClicked: view.star()
                                }
                                // Somebody wrote its words and chose its cover.
                                Button {
                                    id: more
                                    objectName: "collectionMore"
                                    visible: view.ofCollection && (view.collection.byId || "") !== "" && view.collection.byId !== People.myId && view.collection.byStaff !== true && People.available
                                    onArt: true
                                    iconName: "ellipsis"
                                    tip: qsTr("More")
                                    Accessible.name: qsTr("More")
                                    onClicked: menu.popup(more, 0, more.height + 4)
                                }
                                // The arrows walk along them, and Down goes to what is in it.
                                Keys.onPressed: event => {
                                    const from = [addAll, make, openIt, starAll, more].find(b => b.activeFocus)
                                    if (!from || event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier)
                                        return
                                    if (event.key === Qt.Key_Down)
                                        view.focusFirst()
                                    else if (event.key === Qt.Key_Right)
                                        grid.headerItem.walk(from, 1)
                                    else if (event.key === Qt.Key_Left && grid.headerItem.beside(from, 0) !== grid.headerItem.firstButton)
                                        grid.headerItem.walk(from, -1)
                                    else
                                        return
                                    event.accepted = true
                                }
                            }
                        }
                        Row {
                            id: tools
                            y: Math.round((parent.height - height) / 2)
                            spacing: 8

                            StoreFollow {
                                visible: view.ofCreator && view.maker.key !== undefined
                                creator: view.ofCreator ? view.maker : null
                            }
                            Button {
                                visible: view.ofCreator && Creators.count > 0
                                iconName: "users"
                                text: qsTr("Everybody you follow")
                                onClicked: view.host.openPlace({ kind: "creators" })
                            }
                        }
                    }
                }

                Row {
                    visible: view.ofCreator && view.state_ === "ready" && view.all.length > 1
                    spacing: 12

                    Segmented {
                        value: view.order
                        options: [{ value: "known", label: qsTr("Best known") }, { value: "latest", label: qsTr("Latest") }]
                        onPicked: v => {
                            view.order = v
                            value = Qt.binding(() => view.order)
                        }
                    }
                    Segmented {
                        visible: view.kinds.length > 1
                        value: view.only
                        options: [{ value: "", label: qsTr("Everything") }].concat(view.kinds.map(k => ({ value: k, label: view.host.labelOf(k) })))
                        onPicked: v => {
                            view.only = v
                            value = Qt.binding(() => view.only)
                        }
                    }
                }
            }
        }

        delegate: Item {
            id: cell

            required property int index
            readonly property var entry: view.kind === "creators" || view.kind === "collections" ? null : view.items[index] || null
            readonly property var panel: view.kind === "collections" ? view.panels[index] || null : null
            readonly property var who: view.kind === "creators" ? view.followed[index] || null : null

            width: grid.cellWidth
            height: grid.cellHeight

            onActiveFocusChanged: if (activeFocus && built.item) built.item.forceActiveFocus(Qt.TabFocusReason)

            Loader {
                id: built
                width: parent.width - 18
                height: parent.height - (view.kind === "collections" ? 18 : 14)
                focus: true
                sourceComponent: cell.who ? person : cell.entry ? project : cell.panel ? collected : view.awaited > 0 ? standIn : null
            }
            Component {
                id: project
                StoreCard {
                    id: card
                    entry: cell.entry
                    // A mod among shaders says so; what the page is about does not.
                    noted: view.ofCollection
                    lines: view.noteLines
                    kind: view.ofCollection && hit && hit.type !== (view.collection.kind || view.type) ? hit.type : ""
                    focus: true
                    onOpened: view.host.showProject(hit, card)
                    onInstallRequested: anchor => view.host.install(hit, anchor)
                    onInstanceRequested: id => view.host.openInstance(Library.byId(id))
                }
            }
            Component {
                id: collected
                StoreCollection {
                    entry: cell.panel
                    focus: true
                    named: !view.special
                    // Said while there are others to tell it from.
                    mark: !view.special && view.panels.length > view.collections.length && cell.index < view.collections.length ? qsTr("This week") : ""
                    onOpened: view.host.openPlace({ kind: "collection", id: entry.id, known: entry })
                }
            }
            Component {
                id: standIn
                Skeleton { radius: Theme.radiusLg }
            }
            Component {
                id: person
                StorePerson {
                    who: cell.who
                    focus: true
                    onOpened: view.host.openCreator(who)
                }
            }
        }

        // Waiting, gone, or nothing here
        Flow {
            visible: view.state_ === "loading"
            parent: grid.contentItem
            y: 0
            width: grid.width
            spacing: 18

            Repeater {
                model: view.state_ === "loading" ? view.columns * 2 : 0
                Skeleton {
                    width: grid.cellWidth - 18
                    height: Math.round(width * 9 / 16)
                    radius: Theme.radiusLg
                }
            }
        }
    }

    LazyMenu {
        id: menu
        prebuild: false
        menu: Menu {
            MenuItem {
                text: qsTr("Report this collection")
                iconName: "flag"
                onTriggered: reportAsk.build().ask()
            }
        }
    }
    LazyDialog {
        id: reportAsk
        dialog: ReportDialog {
            title: qsTr("Report this collection?")
            subtitle: qsTr("Portal staff will check its name, text and cover. The person who made it isn't told who reported it.")
            whys: ["rude", "sexual", "spam", "pretending", "other"]
            onReported: why => Storefront.reportCollection(view.collection.id, why)
        }
    }
    Connections {
        target: Storefront
        function onCollectionReported(message) {
            if (message === "")
                App.toast("success", qsTr("Thanks. Portal staff will check it"), "")
            else
                App.toast("error", qsTr("That did not work"), message)
        }
    }

    EmptyState {
        visible: view.state_ !== "ready" && view.state_ !== "loading" || view.state_ === "ready" && view.items.length === 0 && view.kind !== "creators" && view.kind !== "collections"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(150, (parent.height - height) / 2)
        iconName: view.state_ === "none" ? "users" : view.state_ === "gone" || view.state_ === "ready" ? "search-x" : "wifi-off"
        quiet: view.state_ === "ready"
        title: view.state_ === "none" ? qsTr("You don't follow anyone yet")
            : view.state_ === "ready" ? qsTr("Nothing published yet")
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("This creator is no longer there") : view.kind === "collection" ? qsTr("This collection is no longer there") : qsTr("This is not on the page any more"))
            : view.state_ === "offline" ? qsTr("No connection") : qsTr("Can't load this page")
        detail: view.state_ === "none" ? qsTr("Open a pack or mod you like, select its author and follow them. Their new releases show up here.")
            : view.state_ === "ready" ? ""
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("They may have closed their account on the site.") : view.kind === "collection" ? qsTr("The person who made it may have deleted it.") : qsTr("The front page changes every day. You can still find it with search."))
            : view.state_ === "offline" ? qsTr("Check your connection and try again.") : qsTr("The site had an error. Try again in a few minutes.")

        Button {
            visible: view.state_ === "offline" || view.state_ === "failed"
            variant: "primary"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: view.kind === "collections" ? view.askAgain() : view.kind === "collection" ? Storefront.retryCollection(view.place.id || "") : Creators.retry()
        }
    }
}
