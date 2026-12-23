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
// { kind: "collections", earlier } or { kind: "creators" }. It holds names, and for a collection what its poster knew (`known`), so the back button can bring it up again.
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
    // Those of the weeks before, one after the other.
    readonly property bool earlier: kind === "collections" && place.earlier === true
    readonly property var before: earlier && Storefront.collected >= 0 ? Storefront.earlierCollections(type) : ({ state: "loading", items: [] })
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
    readonly property var panels: earlier ? before.items : kind === "collections" ? collections : []
    readonly property string title: kind === "collections" ? (week && !earlier ? week.title : qsTr("Collections")) : ofCreator ? maker.name || "" : kind === "collection" ? (collection ? collection.title : "") : kind === "section" ? whole.title || "" : qsTr("Creators you follow")
    readonly property string about: earlier ? qsTr("From the last eight weeks") : kind === "collections" ? (week ? week.reason : qsTr("Small sets that belong together, each put together by hand.")) : ofCreator ? maker.about || "" : kind === "collection" ? (collection ? collection.text : "") : kind === "section" ? whole.text || ""
        : qsTr("New releases show up on Discover's front page and in your notifications. Only you can see who is here.")
    readonly property string state_: {
        if (comes)
            return "loading"
        if (ofCreator)
            return maker.state || "loading"
        if (kind === "creators")
            return followed.length > 0 ? "ready" : "none"
        if (earlier)
            return before.state === "gone" ? "ready" : before.state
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

    readonly property int columns: Math.max(1, Math.floor((width - host.gutter + 18) / (kind === "creators" ? 340 : kind === "collections" ? 380 : 288)))

    // All of a collection is starred as a list of its name, so it can be found, shared and added again as one.
    // Two curators may use the same name for different things.
    readonly property string listName: !ofCollection ? "" : (collection.byId || "") !== "" ? collection.title + " (" + collection.by + ")" : collection.title
    readonly property bool starred: ofCollection && Favorites.count >= 0 && Favorites.lists.length >= 0 && hits.every(h => Favorites.has(h))
    function star() {
        const there = Favorites.lists.find(l => l.name === listName)
        const list = there ? there.id : Favorites.addList(listName)
        if (list === "")
            return
        for (const hit of hits)
            Favorites.setInList(hit, list, true)
    }

    function load() {
        only = ""
        order = "known"
        // Asked of `place` itself: what is worked out from it may still be about the page before.
        if (place.kind === "creator")
            Creators.open(place.creator)
        else
            Storefront.load(type)
        grid.currentIndex = -1
        grid.positionViewAtBeginning()
    }
    onPlaceChanged: load()
    Component.onCompleted: load()

    function focusFirst() {
        if (grid.count === 0) {
            (grid.headerItem.backButton.visible ? grid.headerItem.backButton : leave).forceActiveFocus(Qt.TabFocusReason)
            return true
        }
        grid.currentIndex = Math.max(0, grid.currentIndex)
        grid.forceActiveFocus(Qt.TabFocusReason)
        return true
    }

    GridView {
        id: grid
        objectName: "storePlace"
        anchors.fill: parent
        focus: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 600
        bottomMargin: 48
        cellWidth: Math.floor((width - view.host.gutter + 18) / view.columns)
        cellHeight: view.kind === "creators" ? 84 : view.kind === "collections" ? 340 + 18 : Math.round((cellWidth - 18) * 9 / 16) + 78 + 14 + (view.noteLines - 2) * 18
        model: view.state_ !== "ready" ? 0 : view.kind === "creators" ? view.followed.length : view.kind === "collections" ? view.panels.length : view.items.length
        currentIndex: -1
        highlightMoveDuration: Theme.fast
        keyNavigationEnabled: true

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel {
            flickable: grid
        }
        Keys.onUpPressed: event => {
            if (currentIndex < view.columns)
                headerItem.backButton.forceActiveFocus(Qt.BacktabFocusReason)
            else
                event.accepted = false
        }

        header: Item {
            width: grid.width
            height: head.y + head.height + 24
            readonly property alias backButton: back

            // It grows as more is known. Whoever is still at the top stays at the top.
            property real was: 0
            onHeightChanged: {
                if (grid.contentY <= 1 - was)
                    Qt.callLater(grid.positionViewAtBeginning)
                was = height
            }

            Column {
                id: head
                y: 24
                width: grid.width - view.host.gutter
                spacing: 18

                Item {
                    width: parent.width
                    // Its room is kept while it is asked for, so nothing jumps when it is here.
                    readonly property bool pictured: view.ofCollection || view.comes
                    height: pictured ? Math.max(340, crown.height + 64) : crown.height

                    // A picture shown whole stands on the right, and the words end before it.
                    readonly property real wordsEnd: coverArt.item && coverArt.item.framed ? Math.max(280, width * 0.56 - 32 - 24) : width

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
                            StoreMaker {
                                collection: view.collection
                                role: "body"
                                face: true
                            }
                            Label {
                                visible: view.have > 0
                                text: qsTr("You have %1 of %2").arg(view.have).arg(view.hits.length + view.rest.length)
                                color: Theme.onArtMuted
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
                                    id: addAll
                                    objectName: "collectionAdd"
                                    // Not with only the first of them.
                                    enabled: !view.comes
                                    visible: view.addable.length > 0
                                    variant: view.addsSome || view.addsUnsure ? "secondary" : "primary"
                                    iconName: "plus"
                                    text: view.addsSome && !view.addsUnsure ? qsTr("Add %1 of %2 to an instance").arg(view.addable.length).arg(view.hits.length) : qsTr("Add to an instance")
                                    tip: view.addsSome ? qsTr("A modpack makes an instance of its own") : ""
                                    onClicked: view.host.withPopup("favoritesAdd", "FavoritesAddDialog.qml", d => d.openWith(view.addable, view.title, view.host.contextId))
                                    Keys.onDownPressed: view.focusFirst()
                                    Keys.onRightPressed: (starAll.enabled ? starAll : back).forceActiveFocus(Qt.TabFocusReason)
                                }
                                Button {
                                    id: starAll
                                    objectName: "collectionStar"
                                    enabled: !view.starred && !view.comes
                                    iconName: view.starred ? "check" : "star"
                                    text: view.starred ? qsTr("In your favorites") : qsTr("Add all to favorites")
                                    tip: view.starred ? "" : qsTr("They become a list called %1").arg(view.listName)
                                    onClicked: {
                                        // It is done with after this, and the keyboard needs somewhere to be.
                                        if (activeFocus)
                                            back.forceActiveFocus(Qt.TabFocusReason)
                                        view.star()
                                    }
                                    Keys.onDownPressed: view.focusFirst()
                                    Keys.onRightPressed: (more.visible ? more : back).forceActiveFocus(Qt.TabFocusReason)
                                    Keys.onLeftPressed: if (addAll.visible) addAll.forceActiveFocus(Qt.TabFocusReason)
                                }
                                // Somebody wrote its words and chose its cover.
                                Button {
                                    id: more
                                    objectName: "collectionMore"
                                    visible: view.ofCollection && (view.collection.byId || "") !== "" && view.collection.byId !== People.myId && People.available
                                    iconName: "ellipsis"
                                    tip: qsTr("More")
                                    Accessible.name: qsTr("More")
                                    Keys.onDownPressed: view.focusFirst()
                                    Keys.onRightPressed: back.forceActiveFocus(Qt.TabFocusReason)
                                    Keys.onLeftPressed: if (starAll.enabled || addAll.visible) (starAll.enabled ? starAll : addAll).forceActiveFocus(Qt.TabFocusReason)
                                    onClicked: menu.popup(more, 0, more.height + 4)
                                }
                            }
                        }
                        Row {
                            id: tools
                            // On a picture it stands on one line with the other buttons.
                            y: Math.round((parent.height - height) / (view.ofCollection ? 1 : 2))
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
                            Button {
                                id: back
                                objectName: "storePlaceBack"
                                // Where a collection is gone, the way back stands below the words that say so.
                                visible: !(view.kind === "collection" && view.state_ === "gone")
                                iconName: "arrow-left"
                                text: view.place.from === "favorites" ? qsTr("Favorites") : qsTr("Front page")
                                Keys.onDownPressed: if (grid.count > 0) view.focusFirst()
                                Keys.onLeftPressed: if (view.ofCollection && (more.visible || starAll.enabled || addAll.visible)) (more.visible ? more : starAll.enabled ? starAll : addAll).forceActiveFocus(Qt.TabFocusReason)
                                onClicked: view.host.leavePlace()
                            }
                        }
                    }
                }

                Segmented {
                    objectName: "collectionWeeks"
                    visible: view.kind === "collections" && (view.earlier || view.week !== null && People.available)
                    value: view.earlier ? "earlier" : "now"
                    options: [{ value: "now", label: qsTr("This week") }, { value: "earlier", label: qsTr("Earlier weeks") }]
                    onPicked: v => view.host.openPlace(v === "earlier" ? { kind: "collections", earlier: true } : { kind: "collections" })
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
                height: parent.height - (cell.panel ? 18 : 14)
                focus: true
                sourceComponent: cell.who ? person : cell.entry ? project : cell.panel ? collected : null
            }
            Component {
                id: project
                StoreCard {
                    id: card
                    entry: cell.entry
                    // More than one kind of thing in it: each says what it is.
                    noted: view.ofCollection
                    lines: view.noteLines
                    kind: view.ofCollection && view.collection.type === "" && hit ? hit.type : ""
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
                    onOpened: view.host.openPlace({ kind: "collection", id: entry.id, known: entry })
                }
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
            subtitle: qsTr("Portal's team looks at its name, its words and its cover. Whoever made it is not told who reported it.")
            whys: ["rude", "sexual", "spam", "pretending", "other"]
            onReported: why => Storefront.reportCollection(view.collection.id, why)
        }
    }
    Connections {
        target: Storefront
        function onCollectionReported(message) {
            if (message === "")
                App.toast("success", qsTr("Thank you. It will be looked at"), "")
            else
                App.toast("error", qsTr("That did not work"), message)
        }
    }

    EmptyState {
        visible: view.state_ !== "ready" && view.state_ !== "loading" || view.state_ === "ready" && view.items.length === 0 && view.kind !== "creators" && (view.kind !== "collections" || view.earlier && view.panels.length === 0)
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(150, (parent.height - height) / 2)
        iconName: view.state_ === "none" ? "users" : view.state_ === "gone" || view.state_ === "ready" ? "search-x" : "wifi-off"
        quiet: view.state_ === "ready"
        title: view.state_ === "none" ? qsTr("You follow nobody yet")
            : view.earlier && view.state_ === "ready" ? qsTr("Nothing from earlier weeks yet")
            : view.state_ === "ready" ? qsTr("Nothing published yet")
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("This creator is no longer there") : view.kind === "collection" ? qsTr("This collection is no longer there") : qsTr("This is not on the page any more"))
            : view.state_ === "offline" ? qsTr("No connection") : qsTr("Can't load this page")
        detail: view.state_ === "none" ? qsTr("Open a pack or mod you like, press its maker's name and follow them. What they make next finds you.")
            : view.state_ === "ready" ? ""
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("They may have closed their account on the site.") : view.kind === "collection" ? qsTr("Whoever made it may have taken it back.") : qsTr("The front page is new every day. What was here is still in the search."))
            : view.state_ === "offline" ? qsTr("Check your connection and try again.") : qsTr("The site answered with an error. It usually clears up within minutes.")

        Button {
            visible: view.state_ === "offline" || view.state_ === "failed"
            variant: "primary"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: view.earlier ? Storefront.retryEarlier(view.type) : view.kind === "collection" ? Storefront.retryCollection(view.place.id || "") : Creators.retry()
        }
        Button {
            id: leave
            visible: view.state_ === "gone" || view.state_ === "none"
            text: qsTr("Front page")
            onClicked: view.host.leavePlace()
        }
    }
}
