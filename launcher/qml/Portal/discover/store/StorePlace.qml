import QtQuick
import Portal
import Portal.Backend
import ".."
import "../../Format.js" as Format
import "../DiscoverUtil.js" as Util

// A page behind the front page: one creator's work, one collection, everything in a section, or the creators somebody
// follows. All four are a heading and a grid; what differs is who says what is in it.
//
// `place` is { kind: "creator", creator: { key, name, face } }, { kind: "collection", id }, { kind: "section", key } or
// { kind: "creators" }. It only holds names, so the back button can bring it up again.
FocusScope {
    id: view

    required property Item host
    property var place: ({})

    readonly property string kind: place.kind || ""
    readonly property string type: host.type
    readonly property bool ofCreator: kind === "creator"
    readonly property var maker: ofCreator && Creators.page.key === (place.creator || {}).key ? Creators.page : ofCreator ? place.creator : ({})
    readonly property var collection: {
        if (kind !== "collection" || Storefront.revision < 0)
            return null
        for (const section of Storefront.page(type).sections) {
            if (section.form === "collections")
                return section.items.find(one => one.id === place.id) || null
        }
        return null
    }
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
    readonly property string title: ofCreator ? maker.name || "" : kind === "collection" ? (collection ? collection.title : "") : kind === "section" ? whole.title || "" : qsTr("Creators you follow")
    readonly property string about: ofCreator ? maker.about || "" : kind === "collection" ? (collection ? collection.text : "") : kind === "section" ? whole.text || ""
        : qsTr("New releases show up on Discover's front page and in your notifications. Only you can see who is here.")
    readonly property string state_: {
        if (ofCreator)
            return maker.state || "loading"
        if (kind === "creators")
            return followed.length > 0 ? "ready" : "none"
        // The page it stood on is still being put together, or no longer has it.
        return all.length > 0 ? "ready" : Storefront.state === "loading" ? "loading" : "gone"
    }

    readonly property int columns: Math.max(1, Math.floor((width - host.gutter + 18) / (kind === "creators" ? 340 : 288)))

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
            back.forceActiveFocus(Qt.TabFocusReason)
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
        cellHeight: view.kind === "creators" ? 84 : Math.round((cellWidth - 18) * 9 / 16) + 78 + 14
        model: view.state_ !== "ready" ? 0 : view.kind === "creators" ? view.followed.length : view.items.length
        currentIndex: -1
        highlightMoveDuration: Theme.fast
        keyNavigationEnabled: true

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel {
            flickable: grid
        }
        Keys.onUpPressed: event => {
            if (currentIndex < view.columns)
                back.forceActiveFocus(Qt.BacktabFocusReason)
            else
                event.accepted = false
        }

        header: Item {
            width: grid.width
            height: head.y + head.height + 24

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

                Row {
                    width: parent.width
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
                            width: parent.width
                            text: view.title
                            role: "display"
                            font.pixelSize: 40
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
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
                            width: Math.min(parent.width, 720)
                            text: view.about
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            maximumLineCount: 4
                            lineHeight: 1.3
                        }
                        Label {
                            visible: view.kind === "collection" && text !== ""
                            text: view.collection && view.collection.by ? qsTr("Picked by %1").arg(view.collection.by) : ""
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                    Row {
                        id: tools
                        anchors.verticalCenter: parent.verticalCenter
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
                            iconName: "arrow-left"
                            text: qsTr("Front page")
                            Keys.onDownPressed: if (grid.count > 0) view.focusFirst()
                            onClicked: view.host.leavePlace()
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
            readonly property var entry: view.kind === "creators" ? null : view.items[index] || null
            readonly property var who: view.kind === "creators" ? view.followed[index] || null : null

            width: grid.cellWidth
            height: grid.cellHeight

            onActiveFocusChanged: if (activeFocus && built.item) built.item.forceActiveFocus(Qt.TabFocusReason)

            Loader {
                id: built
                width: parent.width - 18
                height: parent.height - 14
                focus: true
                sourceComponent: cell.who ? person : cell.entry ? project : null
            }
            Component {
                id: project
                StoreCard {
                    id: card
                    entry: cell.entry
                    focus: true
                    onOpened: view.host.showProject(hit, card)
                    onInstallRequested: anchor => view.host.install(hit, anchor)
                    onInstanceRequested: id => view.host.openInstance(Library.byId(id))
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

    EmptyState {
        visible: view.state_ !== "ready" && view.state_ !== "loading" || view.state_ === "ready" && view.items.length === 0 && view.kind !== "creators"
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(150, (parent.height - height) / 2)
        iconName: view.state_ === "none" ? "users" : view.state_ === "gone" || view.state_ === "ready" ? "search-x" : "wifi-off"
        quiet: view.state_ === "ready"
        title: view.state_ === "none" ? qsTr("You follow nobody yet")
            : view.state_ === "ready" ? qsTr("Nothing published yet")
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("This creator is no longer there") : qsTr("This is not on the page any more"))
            : view.state_ === "offline" ? qsTr("No connection") : qsTr("Can't load this page")
        detail: view.state_ === "none" ? qsTr("Open a pack or mod you like, press its maker's name and follow them. What they make next finds you.")
            : view.state_ === "ready" ? ""
            : view.state_ === "gone" ? (view.ofCreator ? qsTr("They may have closed their account on the site.") : qsTr("The front page is new every day. What was here is still in the search."))
            : view.state_ === "offline" ? qsTr("Check your connection and try again.") : qsTr("The site answered with an error. It usually clears up within minutes.")

        Button {
            visible: view.state_ === "offline" || view.state_ === "failed"
            variant: "primary"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: Creators.retry()
        }
        Button {
            visible: view.state_ === "gone" || view.state_ === "none"
            text: qsTr("Front page")
            onClicked: view.host.leavePlace()
        }
    }
}
