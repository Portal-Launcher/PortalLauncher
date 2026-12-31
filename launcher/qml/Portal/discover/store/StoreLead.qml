import QtQuick
import Portal
import Portal.Backend
import ".."
import "../DiscoverUtil.js" as Util

// The top of the front page: one project at the size of a poster, and the short list it was
// chosen from beside it. Nothing here moves by itself; a click on another name puts it up.
Item {
    id: lead

    required property var section
    required property var front

    readonly property var items: section.items
    property int at: 0
    onSectionChanged: at = 0
    readonly property var entry: items[Math.min(at, items.length - 1)] || null
    readonly property var hit: entry ? entry.hit : null
    // Beside it on a wide window, below it on a narrow one.
    readonly property bool beside: width >= 900
    readonly property bool listed: items.length > 1
    readonly property real listWidth: Math.round(Math.max(270, Math.min(350, width * 0.28)))
    readonly property real stageHeight: beside ? height : listed ? height - 84 : height

    function heightFor(w) {
        return w >= 900 ? Math.round(Math.max(380, Math.min(520, w * 0.35))) : Math.round(Math.max(300, w * 0.5)) + (listed ? 84 : 0)
    }

    StoreItem {
        id: stage
        objectName: "storeLead"
        width: lead.beside && lead.listed ? lead.width - lead.listWidth - 14 : lead.width
        height: lead.stageHeight
        entry: lead.entry
        actionItem: action
        flightTitle: title
        onOpened: lead.front.opened(hit, stage)
        onInstallRequested: anchor => lead.front.installRequested(hit, anchor)
        onInstanceRequested: id => lead.front.instanceRequested(id)

        // The one before stays under the new one until its picture is there, so changing never
        // shows an empty frame.
        StoreArt {
            id: under
            anchors.fill: parent
            sideScrim: true
            scrim: 0.9
            scrimFrom: 0.72
            wordsTo: words.reach
            footRoom: 76
            decodeSize: Qt.size(1920, 1080)
            full: true
        }
        StoreArt {
            id: over
            anchors.fill: parent
            hit: stage.hit
            hot: stage.hovered
            sideScrim: true
            scrim: 0.9
            scrimFrom: 0.72
            wordsTo: words.reach
            footRoom: 76
            decodeSize: Qt.size(1920, 1080)
            full: true

            NumberAnimation on opacity {
                id: arrive
                running: false
                from: 0
                to: 1
                duration: Theme.slow
                onStopped: under.hit = over.hit
            }
        }
        Connections {
            target: lead
            function onAtChanged() { arrive.restart() }
        }
        Component.onCompleted: under.hit = over.hit

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: Theme.onArtRim
        }
        StoreTag {
            hit: stage.hit
            card: stage.state_
            hot: stage.hot
            inset: 20
            starred: false
        }

        Column {
            id: words
            // As wide as what is written is, which on most is less than it may be.
            readonly property real reach: parent.width > 0 ? Math.min(1, (x + Math.max(title.contentWidth, about.contentWidth) + 12) / parent.width) : 0.5
            x: 32
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 30
            // They end before a picture that is shown whole on the right.
            width: Math.max(260, Math.min(560, parent.width - 64, over.framedFrom - 32 - 24))
            spacing: 0

            Row {
                visible: stage.why !== ""
                spacing: 10
                height: 34

                StoreLine {
                    id: days
                    height: 22
                    barWidth: 4
                    days: lead.entry && lead.entry.line ? lead.entry.line : []
                    ink: Theme.accentText
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -4
                }
                Label {
                    width: Math.min(implicitWidth, words.width - (days.visible ? days.width + 10 : 0))
                    text: stage.why
                    role: "strong"
                    font.pixelSize: 14
                    color: Theme.onArt
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -4
                }
            }
            Label {
                id: title
                width: parent.width
                text: stage.hit ? stage.hit.title : ""
                role: "hero"
                font.pixelSize: text.length > 26 ? 44 : 58
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                lineHeightMode: Text.FixedHeight
                lineHeight: Math.round(font.pixelSize * 1.14)
            }
            Item { width: 1; height: 10 }
            Label {
                id: about
                width: Math.min(480, parent.width)
                text: stage.hit ? stage.hit.summary : ""
                role: "title"
                font.weight: Font.Normal
                color: Theme.onArtMuted
                wrapMode: Text.WordWrap
                maximumLineCount: title.lineCount > 1 && stage.height < 440 ? 2 : 3
                elide: Text.ElideRight
                lineHeight: 1.25
            }
            Item { width: 1; height: 20 }
            Row {
                spacing: 18

                StoreAction {
                    id: action
                    card: stage.state_
                    strong: true
                    size: "lg"
                    onActed: stage.act()
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: action.height
                    height: action.height
                    radius: Theme.radius
                    color: Theme.artTag

                    FavoriteStar {
                        anchors.fill: parent
                        glyphSize: 18
                        onArt: true
                        hit: stage.hit
                    }
                }
                DiscoverSourceMark {
                    anchors.verticalCenter: parent.verticalCenter
                    source: stage.hit ? stage.hit.source : ""
                    alsoOn: stage.hit ? stage.hit.alsoOn : ""
                    size: 15
                    labelled: true
                    labelColor: Theme.onArtMuted
                }
                RatingMark {
                    anchors.verticalCenter: parent.verticalCenter
                    hit: stage.hit
                    glyph: 15
                    ink: Theme.onArtMuted
                    inkSoft: Theme.onArtMuted
                }
                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        const h = stage.hit
                        if (!h)
                            return ""
                        const said = []
                        // Found for the version somebody plays: that is the one to say, not its newest.
                        const found = lead.entry || {}
                        const version = found.version || h.gameVersions[0]
                        if (version)
                            said.push(version)
                        // The one it was found for comes first; three are enough to know.
                        const loaders = (found.loader ? [found.loader] : []).concat(h.loaders.filter(l => l !== found.loader))
                        if (loaders.length > 0)
                            said.push(loaders.slice(0, 3).map(l => Discover.loaderLabel(l)).join(", "))
                        said.push(qsTr("by %1").arg(h.author))
                        return said.join("   ")
                    }
                    color: Theme.onArtMuted
                }
            }
        }
        FocusRing {
            visible: stage.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    // The five, in the order they were chosen. The one that is up is marked; nothing changes place.
    Grid {
        visible: lead.listed
        x: lead.beside ? lead.width - lead.listWidth : 0
        y: lead.beside ? 0 : lead.stageHeight + 12
        columns: lead.beside ? 1 : lead.items.length
        spacing: 8

        Repeater {
            model: lead.listed ? lead.items : []

            Item {
                id: pick

                required property var modelData
                required property int index
                readonly property bool up: lead.at === index
                readonly property string why: stage.reasonOf(modelData)
                readonly property bool hot: near.hovered || activeFocus
                readonly property bool storeStop: true

                width: lead.beside ? lead.listWidth : (lead.width - (lead.items.length - 1) * 8) / lead.items.length
                height: lead.beside ? (lead.height - (lead.items.length - 1) * 8) / lead.items.length : 72
                activeFocusOnTab: true

                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.hit.title
                Accessible.description: why
                Accessible.checked: up
                Accessible.onPressAction: lead.at = index
                Keys.onSpacePressed: lead.at = index
                Keys.onReturnPressed: up ? stage.opened() : lead.at = index
                Keys.onEnterPressed: up ? stage.opened() : lead.at = index

                HoverHandler {
                    id: near
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: lead.at = pick.index
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: pick.up ? Theme.raised : pick.hot ? Theme.surface : "transparent"
                    border.width: 1
                    border.color: pick.up ? Theme.accentLine : pick.hot ? Theme.line : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }
                }
                StoreArt {
                    id: thumb
                    x: 8
                    y: 8
                    height: parent.height - 16
                    width: named.visible ? Math.round(height * 1.5) : parent.width - 16
                    hit: pick.modelData.hit
                    radius: Theme.radius
                    decodeSize: Qt.size(384, 216)
                }
                Column {
                    id: named
                    // Too narrow for a name beside it, the picture takes the whole place: its name is on the poster.
                    visible: lead.beside || pick.width > 230
                    x: thumb.x + thumb.width + 12
                    width: parent.width - x - 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3

                    Label {
                        id: called
                        width: parent.width
                        text: pick.modelData.hit.title
                        role: "title"
                        font.pixelSize: 14
                        wrapMode: Text.WordWrap
                        maximumLineCount: lead.beside ? 2 : 1
                    }
                    Label {
                        width: parent.width
                        text: pick.why
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        maximumLineCount: lead.beside && called.lineCount < 2 ? 2 : 1
                    }
                }
                FocusRing {
                    visible: pick.activeFocus
                    ringRadius: Theme.radiusLg
                }
            }
        }
    }
}
