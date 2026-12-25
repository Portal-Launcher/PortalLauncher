import QtQuick
import Portal
import Portal.Backend
import "../discover/store"

// Packs to play next, from Discover's front page, for a library that is too small to fill the
// place Keep playing has. The section is Discover's own, with its reason, so what stands here is
// what stands there today.
Item {
    id: picks

    // Asked for only while it is on: a library that has grown never calls for it.
    property bool on: false
    // How many stand side by side, how wide each is and what is between them: the page's own places, so packs of
    // your own can stand in the first of them.
    property int across: 4
    property real cardWidth: 298
    property real between: 16
    // The first pack stands elsewhere on the page, and is left out of the row.
    property bool leads: false
    // Under one another instead, beside your own screenshots: `across` lines with a small picture each.
    property bool listed: false
    property real listHeight: 212
    readonly property var lead: section ? section.items[0] : null
    // Of words under each name.
    property int lines: 1

    readonly property int stamp: Storefront.revision >= 0 ? Storefront.stampOf("modpack") : 0
    readonly property var section: {
        if (!on || stamp < 0)
            return null
        const sections = Storefront.page("modpack").sections
        // What goes with your own pack first, then what is there for everybody.
        for (const key of ["because", "fresh", "quiet", "rising"]) {
            const found = sections.find(s => s.key === key && s.items.length > across && s.items[0].hit)
            if (found)
                return found
        }
        // A thin day: the fullest of them, before nothing at all.
        const some = sections.filter(s => ["because", "fresh", "quiet", "rising"].includes(s.key) && s.items.length > 1 && s.items[0].hit)
        return some.length > 0 ? some.reduce((most, s) => s.items.length > most.items.length ? s : most) : null
    }
    // Nothing gets through. A site that is slow or in trouble by itself is another thing.
    readonly property bool lineDown: Connection.offline || Connection.troubled || Connection.signInPage
    // What there is no page for, in the words of the one who shows it: the internet, or the site.
    readonly property bool lost: lineDown || back || Storefront.problem === "offline"
    // The place is kept while the first page is on its way, however slow. Without a connection it is given up sooner.
    readonly property bool loading: on && section === null && (looking.running || Storefront.state === "loading" && !(patience.spent && lineDown))
    readonly property bool shown: !aside && (section !== null || loading)
    // There is none, and none from before.
    readonly property bool none: called && on && (aside || section === null && !loading)
    onNoneChanged: {
        if (!none)
            return
        missed = true
        // The line was back before the sites had given up: nothing else would say that it is worth another try.
        if (!extra)
            soon.restart()
    }
    // That one more try has been had since the line was last down.
    property bool extra: false
    // Asked for since the page was made: before that nobody can say that there is none.
    property bool called: false
    // There was none the last time Home was opened. What stands elsewhere on the page in their place then stays.
    property bool missed: false
    // Something else has the place now, and is not taken away under somebody's hand: `held` while the pointer or the
    // keyboard is on it. The packs come after that.
    property bool aside: false
    property bool held: false
    // The internet came back, and it has not been looked again since.
    property bool back: false

    signal opened(var hit, var origin)
    signal installRequested(var hit, Item anchor)
    signal instanceRequested(string instanceId)
    signal discoverRequested()
    signal arrived(Item line)
    // What has the place now goes away, for the packs or to look for them again.
    signal leaving()

    // Looked for again: the place is kept once more while the answer is on its way.
    function again() {
        aside = false
        back = false
        patience.spent = false
        looking.restart()
        Storefront.retry()
    }
    function renew() {
        if (held || !none || section === null && !back)
            return
        leaving()
        if (section !== null)
            aside = false
        else
            again()
    }
    onLineDownChanged: {
        back = !lineDown && none
        if (lineDown)
            extra = false
        Qt.callLater(renew)
    }
    onHeldChanged: Qt.callLater(renew)
    onSectionChanged: Qt.callLater(renew)
    // The first of them gets the keyboard.
    function enter() {
        const first = listed ? listing.itemAt(0) : rail.itemAtIndex(0)
        if (first)
            first.forceActiveFocus(Qt.TabFocusReason)
    }
    function load() {
        if (on) {
            Storefront.load("modpack")
            called = true
        }
        if (section !== null) {
            aside = false
            missed = false
        }
    }
    onOnChanged: Qt.callLater(load)
    Component.onCompleted: Qt.callLater(load)

    Timer {
        id: soon
        interval: 3000
        onTriggered: {
            if (picks.none && !picks.lineDown && Storefront.problem === "offline") {
                picks.extra = true
                picks.back = true
                picks.renew()
            }
        }
    }
    // An answer that comes at once would look as if the button did nothing.
    Timer {
        id: looking
        interval: 900
    }

    // Without a connection the sites take long to say so.
    Timer {
        id: patience
        property bool spent: false
        interval: 5000
        running: picks.loading
        onTriggered: spent = true
    }

    // With one line, as high as a pack of your own beside them.
    implicitHeight: heading.height + (listed ? listHeight : Math.round(cardWidth * 9 / 16) + 56 + (lines - 1) * 18)

    HomeSection {
        id: heading
        width: parent.width
        // What it goes with is said where there is room for it.
        title: picks.section && picks.section.key === "because" && picks.across > 2 && !picks.listed ? picks.section.title : qsTr("Packs to try")

        Button {
            objectName: "homeDiscoverLink"
            visible: picks.section !== null
            size: "sm"
            variant: "ghost"
            text: qsTr("Discover")
            trailingIconName: "arrow-right"
            onClicked: picks.discoverRequested()
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            Accessible.onPressAction: clicked()
        }
        HomeArrow {
            visible: !picks.listed && picks.across > 1 && rail.count > picks.across
            iconName: "chevron-left"
            tip: qsTr("Previous")
            enabled: rail.contentX > rail.originX + 1
            onClicked: rail.turn(-1)
        }
        HomeArrow {
            visible: !picks.listed && picks.across > 1 && rail.count > picks.across
            iconName: "chevron-right"
            tip: qsTr("Next")
            enabled: rail.contentX < rail.originX + rail.contentWidth - rail.width - 1
            onClicked: rail.turn(1)
        }
    }

    Row {
        y: heading.height
        spacing: picks.between
        visible: picks.loading && !picks.listed

        Repeater {
            model: picks.loading && !picks.listed ? picks.across : 0

            Skeleton {
                width: picks.cardWidth
                height: Math.round(width * 9 / 16)
                radius: Theme.radiusLg
            }
        }
    }

    StoreRail {
        id: rail
        objectName: "homePicks"
        y: heading.height - bleed
        width: parent.width + bleed * 2
        height: parent.height - y
        front: picks
        visible: !picks.listed
        items: !picks.section || picks.listed ? [] : picks.leads ? picks.section.items.slice(1) : picks.section.items
        cardWidth: picks.cardWidth
        across: picks.across
        spacing: picks.between
        lines: picks.lines
    }

    Column {
        y: heading.height
        width: parent.width
        visible: picks.listed

        Repeater {
            id: listing
            model: !picks.listed ? 0 : picks.section ? picks.section.items.slice(0, picks.across) : picks.loading ? picks.across : 0

            HomeRow {
                id: line
                required property var modelData
                required property int index
                readonly property var hit: modelData && modelData.hit ? modelData.hit : null

                objectName: "homePickLine" + index
                x: -10
                width: picks.width + 20
                height: Math.floor(picks.listHeight / picks.across)
                clickable: hit !== null
                current: activeFocus
                activeFocusOnTab: hit !== null
                onActivated: if (hit) picks.opened(hit, line)
                onActiveFocusChanged: if (activeFocus) picks.arrived(line)
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) activated() }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) activated() }
                Keys.onSpacePressed: event => { if (!event.isAutoRepeat) activated() }
                Accessible.role: Accessible.Button
                Accessible.name: hit ? hit.title : ""
                Accessible.description: says.text

                Loader {
                    x: 10
                    width: 72
                    height: 40
                    anchors.verticalCenter: parent.verticalCenter
                    sourceComponent: line.hit ? shownArt : waitingArt

                    Component {
                        id: shownArt
                        StoreArt {
                            hit: line.hit
                            radius: Theme.radiusSm
                            decodeSize: Qt.size(256, 144)
                        }
                    }
                    Component {
                        id: waitingArt
                        Skeleton { radius: Theme.radiusSm }
                    }
                }
                Column {
                    x: 94
                    width: parent.width - x - 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: line.hit ? line.hit.title : ""
                        role: "strong"
                    }
                    Label {
                        id: says
                        width: parent.width
                        text: line.hit ? line.hit.summary : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                }
            }
        }
    }
}
