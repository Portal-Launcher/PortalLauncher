import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// A modpack as its picture: the pack's own art edge to edge, with the name and
// the install action sitting on it. The front page's featured rail and the
// modpack grid are both made of these. A pack with no picture gets its icon on
// obsidian instead of an empty box.
Item {
    id: feature

    property var hit: null
    // A card in the grid rather than on the rail: smaller type, one line of summary.
    property bool compact: false
    property bool current: false

    signal opened()
    signal installRequested(Item anchor)
    signal instanceRequested(string instanceId)

    readonly property bool hot: hover.hovered || activeFocus || current
    readonly property bool hasArt: hit !== null && hit.cover !== ""
    readonly property color ink: Theme.onArt
    readonly property color inkSoft: Theme.alpha(Theme.onArt, 0.8)

    activeFocusOnTab: !compact

    Accessible.role: Accessible.Button
    Accessible.name: hit ? hit.title : ""
    Accessible.description: hit ? hit.summary : ""
    Accessible.onPressAction: feature.opened()

    Keys.onReturnPressed: event => event.modifiers & Qt.ControlModifier ? feature.act() : feature.opened()
    Keys.onEnterPressed: event => event.modifiers & Qt.ControlModifier ? feature.act() : feature.opened()
    Keys.onSpacePressed: feature.opened()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu) {
            feature.offer()
            event.accepted = true
        }
    }

    function act() {
        if (card.kind === "installed")
            feature.instanceRequested(card.info.instanceId)
        else if (card.kind === "failed")
            Discover.retry(card.job)
        else if (card.primary)
            feature.installRequested(button)
    }

    // Where its menu opens: under the button.
    readonly property Item offerAnchor: button

    // The Menu key, and a controller's X: what the button and the star do, under the button.
    // In the grid of results the list opens it instead, for the card it is on.
    property var offerMenu: null
    function offer() {
        if (!offerMenu) {
            const component = Qt.createComponent("DiscoverResultMenu.qml")
            if (component.status !== Component.Ready) {
                console.warn(component.errorString())
                return
            }
            offerMenu = component.createObject(feature, { act: () => feature.act(), openInstance: id => feature.instanceRequested(id) })
        }
        offerMenu.hit = feature.hit
        const anchor = button.visible ? button : feature
        offerMenu.popup(anchor, 0, anchor.height + 6)
    }

    // What the button's tip says about a failed or waiting install, while the keyboard is on the card.
    Tip {
        text: feature.activeFocus ? button.tip : ""
        shown: feature.activeFocus
    }

    DiscoverCardState {
        id: card
        hit: feature.hit
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    // No picture: the pack's icon, large, on the obsidian every cover stands on.
    Rectangle {
        anchors.fill: parent
        visible: !feature.hasArt
        radius: Theme.radiusLg
        color: Theme.obsidian
    }
    DiscoverIcon {
        id: bigIcon
        visible: !feature.hasArt
        anchors.right: parent.right
        anchors.rightMargin: 18
        y: 18
        size: Math.round(parent.height * 0.34)
        source: feature.hit ? feature.hit.icon : ""
        name: feature.hit ? feature.hit.title : ""
    }

    Cover {
        id: art
        anchors.fill: parent
        visible: feature.hasArt
        source: feature.hit ? feature.hit.cover : ""
        placeholder: Theme.obsidian
        decodeSize: feature.compact ? Qt.size(640, 360) : Qt.size(960, 540)
        zoom: feature.hot ? Theme.artZoom : 1.0
        scrim: 0.92
        scrimFrom: feature.compact ? 0.2 : 0.3
        scrimTone: Theme.obsidian
        dim: feature.hot ? 0.0 : 0.08

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on dim {
            NumberAnimation { duration: Theme.normal }
        }
    }
    MouseArea {
        anchors.fill: parent
        onPressed: ahead.press()
        onClicked: feature.opened()
    }
    DiscoverAhead {
        id: ahead
        hit: feature.hit
        hovered: hover.hovered
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: feature.hot ? Theme.lineStrong : Theme.line
    }

    // Where it comes from, top left.
    Rectangle {
        id: originPlate
        x: 12
        y: 12
        width: origin.width + 16
        height: 24
        radius: 6
        color: Theme.alpha(Theme.obsidian, 0.78)

        DiscoverSourceMark {
            id: origin
            anchors.centerIn: parent
            source: feature.hit ? feature.hit.source : ""
            alsoOn: feature.hit ? feature.hit.alsoOn : ""
            size: 13
            labelled: !feature.compact
            labelColor: feature.ink
        }
    }
    // Starred, beside where it comes from on a plate of its own, so it reads on any picture and
    // never sits on the icon that stands in for a missing one.
    Rectangle {
        id: starPlate
        visible: favStar.on || feature.hot
        x: originPlate.x + originPlate.width + 6
        y: 12
        width: 24
        height: 24
        radius: 6
        color: Theme.alpha(Theme.obsidian, 0.78)

        FavoriteStar {
            id: favStar
            objectName: "coverStar"
            anchors.centerIn: parent
            width: 24
            height: 24
            glyphSize: 14
            onArt: true
            hit: feature.hit
        }
    }
    // Already in the library, top right.
    Rectangle {
        visible: card.kind === "installed" || card.kind === "update"
        anchors.right: parent.right
        anchors.rightMargin: 12
        y: 12
        width: owned.implicitWidth + 16
        height: 24
        radius: 6
        color: Theme.alpha(Theme.obsidian, 0.78)

        Label {
            id: owned
            anchors.centerIn: parent
            text: card.kind === "update" ? qsTr("Update waiting") : qsTr("In your library")
            role: "meta"
            color: card.kind === "update" ? Theme.warning : Theme.positive
        }
    }

    Label {
        id: summary
        x: 18
        anchors.bottom: meta.top
        anchors.bottomMargin: feature.compact ? 8 : 10
        width: parent.width - 36
        visible: text !== ""
        text: feature.hit ? feature.hit.summary : ""
        color: feature.inkSoft
        role: feature.compact ? "small" : "body"
        wrapMode: Text.WordWrap
        maximumLineCount: feature.compact ? 1 : 2
        lineHeight: 1.2
    }
    // What flies into the project page's header when this is opened.
    readonly property Item flightIcon: feature.hasArt ? null : bigIcon
    readonly property Item flightTitle: featureTitle

    Label {
        id: featureTitle
        x: 18
        anchors.bottom: summary.visible ? summary.top : meta.top
        anchors.bottomMargin: feature.compact ? 2 : 6
        // Clear of the icon that stands in for a missing picture.
        width: parent.width - 36 - (feature.hasArt ? 0 : bigIcon.size + 8)
        text: feature.hit ? feature.hit.title : ""
        role: "display"
        font.pixelSize: feature.compact ? Math.round(Math.max(20, Math.min(26, feature.width / 15))) : parent.width < 400 ? 24 : 30
        color: feature.ink
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.02
    }

    Row {
        id: meta
        x: 18
        anchors.verticalCenter: button.verticalCenter
        width: Math.max(0, button.x - x - 12)
        clip: true
        spacing: 12

        Label {
            text: feature.hit && feature.hit.gameVersions.length > 0 ? feature.hit.gameVersions[0] : ""
            role: "meta"
            color: feature.inkSoft
        }
        Label {
            visible: text !== ""
            text: feature.hit && feature.hit.loaders.length > 0 ? Discover.loaderLabel(feature.hit.loaders[0]) : ""
            role: "meta"
            color: feature.inkSoft
        }
        Row {
            spacing: 5
            Icon {
                name: "download"
                size: 12
                color: feature.inkSoft
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: feature.hit ? Util.shortCount(feature.hit.downloads) : ""
                role: "meta"
                color: feature.inkSoft
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        RatingMark {
            objectName: "coverRating"
            hit: feature.hit
            glyph: 12
            ink: feature.inkSoft
            inkSoft: feature.inkSoft
        }
    }

    Button {
        id: button
        objectName: "discoverAction"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: feature.compact ? 12 : 14
        visible: card.kind !== "working" && card.kind !== "queued"
        size: feature.compact ? "sm" : "md"
        focusPolicy: Qt.NoFocus
        // Only the card under the pointer gets the violet button.
        variant: feature.hot && card.kind !== "installed" && card.kind !== "failed" ? "primary" : "secondary"
        iconName: card.kind === "installed" ? "play" : card.kind === "failed" ? "rotate-ccw" : card.kind === "update" ? "arrow-up" : card.kind === "blocked" ? "external-link" : "download"
        // The version an install takes is named on the pack's own page; a card keeps it short.
        text: card.kind === "installed" ? qsTr("Open") : card.kind === "install" ? qsTr("Install") : card.buttonText
        tip: card.kind === "failed" || card.kind === "update" || card.kind === "blocked" ? card.caption : ""
        onClicked: feature.act()
    }

    // Progress takes the button's place and runs along the bottom edge.
    Rectangle {
        visible: card.kind === "working" || card.kind === "queued"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: feature.compact ? 12 : 14
        width: progressRow.width + 22
        height: feature.compact ? Theme.controlHeightSm : Theme.controlHeight
        radius: Theme.radius
        color: Theme.alpha(Theme.obsidian, 0.82)

        Row {
            id: progressRow
            anchors.centerIn: parent
            spacing: 8

            Spinner {
                size: 14
                color: feature.ink
                running: parent.parent.visible
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: card.kind === "queued" ? qsTr("Queued") : qsTr("%1  %2%").arg(Util.stageTitle(card.statusText)).arg(Math.round(card.progress * 100))
                role: "strong"
                tabular: true
                color: feature.ink
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    Rectangle {
        visible: card.kind === "working"
        x: 1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        width: (parent.width - 2) * card.progress
        height: 3
        bottomLeftRadius: Theme.radiusLg
        color: Theme.accent
    }

    FocusRing {
        visible: feature.activeFocus || feature.current
        ringRadius: Theme.radiusLg
    }
}
