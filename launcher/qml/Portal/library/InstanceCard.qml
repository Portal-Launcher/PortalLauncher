import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords

// One instance in the library grid: its picture, and under it its icon, its name and what it runs,
// in plain type on the page. The picture is the card; there is no box around the two.
// A resting card is as few items as possible; the status pills,
// the focus ring and the hover controls are only built when they are needed.
Item {
    id: card

    property var instance: null
    // The card the keyboard is on.
    property bool selected: false
    // Part of a selection of many, and whether a selection is being made at all:
    // while one is, a click picks instead of opening and the hover Play stays away.
    property bool picked: false
    property bool picking: false
    // Faded while it is being dragged somewhere.
    property bool dragging: false
    property bool menuOpen: false
    // Said under the name instead of the version, where why it is here matters more (Home).
    property string note: ""
    // What stands under the name: the note, or that it is being played, wherever the card is shown.
    readonly property string line: note.length > 0 ? note : instance !== null && instance.running ? qsTr("Playing now") : ""
    readonly property string when: instance === null ? "" : instance.lastPlayed > 0 ? Format.ago(instance.lastPlayed) : qsTr("Not played yet")
    // The list that holds the cards has keyboard focus, so the selected card shows a ring.
    property bool focusRing: false

    // A plain click, or one with Ctrl or Shift held; the page decides what it means.
    signal clicked(int modifiers)
    signal menuRequested(real x, real y)

    // A card that moves to another place in the grid slides there from where it was:
    // slideFrom(dx, dy) says how far away that was. One that was just made grows in.
    property real glide: 0
    property real glideX: 0
    property real glideY: 0
    property real born: 1

    function slideFrom(dx, dy) {
        glideX = dx
        glideY = dy
        glideAnimation.restart()
    }

    function popIn() {
        bornAnimation.restart()
    }

    // The keyboard, and so a controller, is on this card: it shows what hovering shows.
    readonly property bool keyed: selected && focusRing
    readonly property bool hot: hover.hovered || menuOpen || keyed
    readonly property LaunchState launch: LaunchState {
        instance: card.instance
    }
    readonly property real coverHeight: Math.round(width * 9 / 16)
    readonly property bool active: instance !== null && (instance.running || instance.launching)
    readonly property bool hasStatus: instance !== null && (instance.running || (instance.updateCount > 0 && !active) || instance.shareRole !== "" || instance.pinned || instance.needsAttention)
    // A fact the grid is put in order by, when that is not just when it was last played: "playtime",
    // "size" or "created". Sorted the usual way the order says how recent each is, and the banner,
    // the list view and Home's hero give the time; a time tag on every cover said it again 151 times.
    property string fact: ""
    readonly property string factText: {
        const it = instance
        if (it === null)
            return ""
        switch (fact) {
        // The unplayed ones are the end of the list, and say nothing rather than the same thing each.
        case "playtime": return it.playtime >= 60 ? qsTr("%1 played").arg(Format.playtime(it.playtime)) : ""
        case "size": return it.size >= 0 ? InstanceWords.bytes(it.size) : ""
        case "created": return it.created > 0 ? qsTr("Made %1").arg(Format.ago(it.created).toLowerCase()) : ""
        }
        return ""
    }
    // On the cover, lower left: what a launch is doing or that it failed, and otherwise the fact
    // the grid is sorted by, if any.
    readonly property string stampText: {
        if (instance === null)
            return ""
        if ((instance.launching || instance.fetching === true) && instance.stage.length > 0)
            return instance.stage
        if (launch.phase === "failed" || launch.phase === "cancelled")
            return launch.word
        return factText
    }
    // Where the stamp ends, for a page that puts something else beside it.
    readonly property real stampEnd: stamp.visible ? stamp.x + stamp.width : stamp.x - 8

    implicitHeight: coverHeight + 56
    visible: instance !== null
    scale: tap.pressed ? Theme.pressScaleLarge : 1
    opacity: born * (dragging ? 0.45 : 1)

    Accessible.role: Accessible.Button
    Accessible.name: instance ? instance.name : ""
    Accessible.description: instance ? InstanceWords.spoken(instance) + (instance.running ? "" : ". " + (note.length > 0 ? note : when)) + (stampText.length > 0 ? ". " + stampText : "") : ""
    Accessible.selected: selected || picked
    Accessible.onPressAction: card.clicked(0)

    NumberAnimation {
        id: glideAnimation
        target: card
        property: "glide"
        from: 1
        to: 0
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
    NumberAnimation {
        id: bornAnimation
        target: card
        property: "born"
        from: 0
        to: 1
        duration: Theme.fast
    }

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        acceptedModifiers: Qt.KeyboardModifierMask
        // What a double click does is a setting: start the game, or only open the page. The first
        // click of the two opens it at once, and the page then covers this; SecondPress catches the other.
        onTapped: eventPoint => {
            if (point.modifiers === Qt.NoModifier && !card.picking)
                SecondPress.expect(card.instance, eventPoint.scenePosition)
            card.clicked(point.modifiers)
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => card.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    transform: Translate {
        x: card.glideX * card.glide
        y: card.glideY * card.glide
    }

    InstanceArt {
        id: cover
        width: parent.width
        height: card.coverHeight
        instance: card.instance
        // Enough pixels for a card on a scaled display, in two steps so cards share what is decoded.
        decodeSize: Screen.devicePixelRatio > 1.25 ? Qt.size(768, 432) : Qt.size(384, 216)
        zoom: card.hot ? Theme.artZoom : 1.0
        scrim: card.hot ? 0.5 : 0

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on scrim {
            NumberAnimation { duration: Theme.normal }
        }
    }

    // The edge of the picture: a hair of light at rest, the accent once it is chosen.
    Rectangle {
        id: body
        anchors.fill: cover
        radius: Theme.radiusLg
        color: "transparent"
        border.width: card.picked ? 2 : 1
        border.color: card.selected || card.picked ? Theme.accent : card.hot ? Theme.onArtLineStrong : Theme.dark ? Theme.onArtRim : Theme.line

        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    // The mark of a picked card, top left of the cover; while picking, an empty one on the
    // card under the pointer says a click picks it.
    readonly property bool marked: picked || (picking && hot)
    Loader {
        active: card.marked
        x: 10
        y: 10
        sourceComponent: Rectangle {
            width: 22
            height: 22
            radius: Theme.radiusSm
            color: card.picked ? Theme.accent : Theme.artTag
            border.width: card.picked ? 0 : 1.5
            border.color: Theme.onArtLineStrong

            Icon {
                anchors.centerIn: parent
                visible: card.picked
                name: "check"
                size: 14
                color: Theme.accentInk
            }
        }
    }

    // Status, top left of the cover
    Loader {
        active: card.hasStatus
        x: card.marked ? 40 : 10
        y: 10
        sourceComponent: Row {
            spacing: 6

            // The arrow says what the number counts, as on any update badge.
            StatusPill {
                visible: card.instance !== null && card.instance.updateCount > 0 && !card.active
                text: card.instance ? Number(card.instance.updateCount).toLocaleString(Qt.locale(), "f", 0) : ""
                tone: Theme.onArt
                iconName: "arrow-up"
                Accessible.name: card.instance ? Format.count(card.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
            }
            StatusPill {
                visible: card.instance !== null && card.instance.shareRole !== ""
                text: ""
                tone: Theme.onArt
                iconName: "users"
            }
            StatusPill {
                visible: card.instance !== null && card.instance.pinned
                text: ""
                tone: Theme.onArt
                iconName: "pin"
            }
            StatusPill {
                visible: card.instance !== null && card.instance.needsAttention
                text: qsTr("Needs attention")
                tone: Theme.warning
                iconName: "triangle-alert"
            }
        }
    }

    // Launch progress along the bottom edge of the cover; a download of the game files ahead
    // of time shows there the same way.
    Loader {
        active: card.instance !== null && card.launch.phase !== "idle"
        x: Theme.radiusLg
        y: card.coverHeight - 3
        width: card.width - Theme.radiusLg * 2
        height: 3
        sourceComponent: LaunchLine {
            instance: card.instance
            stays: true
        }
    }
    Loader {
        active: card.instance !== null && card.instance.fetching === true
        x: Theme.radiusLg
        y: card.coverHeight - 3
        sourceComponent: Rectangle {
            height: 3
            radius: 1.5
            width: (card.width - Theme.radiusLg * 2) * (card.instance ? card.instance.progress : 0)
            color: Theme.accent

            Behavior on width {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
            }
        }
    }

    // The launch stage, or the sort's fact, on the art, said in plain case like the words under it.
    Rectangle {
        id: stamp
        x: 10
        y: card.coverHeight - height - 10
        width: Math.min(stampLabel.implicitWidth + 16, card.width - 70)
        height: 24
        radius: Theme.radiusSm
        color: Theme.artTag
        visible: card.instance !== null && card.stampText.length > 0

        Label {
            id: stampLabel
            x: 8
            width: parent.width - 16
            anchors.verticalCenter: parent.verticalCenter
            text: card.stampText
            role: "caption"
            color: card.launch.phase === "failed" ? Theme.danger : Theme.onArt
        }
    }

    // While picking, hover only marks; Play stays for a launch that is under way.
    readonly property bool offering: hot && !picking
    Loader {
        id: actions
        active: card.offering || card.active || card.launch.phase === "failed"
        anchors.fill: cover
        sourceComponent: Item {
            opacity: 0
            Component.onCompleted: opacity = 1

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }

            IconButton {
                visible: card.offering
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                extent: 30
                iconName: "ellipsis"
                onImage: true
                tip: qsTr("More")
                onClicked: card.menuRequested(x, y + height + 4)
            }

            PlayButton {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                onArt: true
                instance: card.instance
                visible: card.offering || card.active || card.launch.phase === "failed"
            }
        }
    }

    // Identity row under the cover
    PackIcon {
        x: 2
        y: card.coverHeight + 14
        width: 34
        height: 34
        source: card.instance ? card.instance.icon : ""
    }

    Label {
        x: 47
        y: card.coverHeight + 12
        width: parent.width - x - 2
        text: card.instance ? card.instance.name : ""
        role: "title"
        font.pixelSize: 14

        // The whole of a name that had to be cut.
        Tip {
            text: card.instance ? card.instance.name : ""
            shown: parent.truncated && card.hot && !card.menuOpen && !card.dragging
        }
    }

    Row {
        id: versionRow
        x: 47
        y: card.coverHeight + 33
        spacing: 7

        Label {
            id: noteLabel
            visible: card.line.length > 0
            width: Math.min(implicitWidth, card.width - 49)
            text: card.line
            role: "small"
            font.weight: card.instance !== null && card.instance.running ? Font.DemiBold : Font.Normal
            color: card.instance !== null && card.instance.running ? Theme.text : Theme.textMuted
        }
        Label {
            visible: card.line.length === 0
            text: card.instance ? card.instance.mcVersion : ""
            role: "meta"
            color: Theme.textMuted
        }
        Label {
            visible: card.line.length === 0
            text: card.instance ? card.instance.loader : ""
            role: "meta"
            color: card.instance ? Theme.loaderColor(card.instance.loader) : Theme.textDim
        }
    }
    // With a note in its place, what it runs stands at the end of the line, where there is room.
    Label {
        anchors.right: parent.right
        anchors.rightMargin: 2
        y: card.coverHeight + 33
        visible: card.line.length > 0 && versionRow.visible && card.instance !== null && card.instance.versionKnown && implicitWidth < card.width - 65 - noteLabel.width
        text: card.instance ? card.instance.mcVersion + "  " + card.instance.loader : ""
        role: "small"
        color: Theme.textMuted
    }

    // When it was last played stands beside the version. Under the pointer the last four weeks take
    // its place, and say what they are.
    readonly property real rest: card.width - versionRow.x - versionRow.width - 18
    Label {
        id: whenLabel
        anchors.right: parent.right
        anchors.rightMargin: 2
        y: card.coverHeight + 33
        visible: card.line.length === 0 && !weeks.visible && implicitWidth <= card.rest
        text: card.when
        role: "small"
        color: Theme.textMuted
    }
    StatsSparkline {
        id: weeks
        anchors.right: parent.right
        anchors.rightMargin: 2
        y: card.coverHeight + 34
        width: implicitWidth
        height: 14
        visible: any && card.hot && card.line.length === 0 && implicitWidth <= card.rest
        values: {
            Stats.revision
            return card.instance && card.hot ? Stats.recentDays(card.instance.instanceId, 28) : []
        }

        HoverHandler {
            id: weeksHover
        }
        Tip {
            text: qsTr("%1 in the last four weeks").arg(Format.playtime(weeks.values.reduce((sum, day) => sum + day, 0)))
            shown: weeksHover.hovered && weeks.visible
        }
    }

    Loader {
        active: card.focusRing && card.selected
        anchors.fill: body
        sourceComponent: FocusRing {
            ringRadius: Theme.radiusLg
            visible: true
        }
    }
}
