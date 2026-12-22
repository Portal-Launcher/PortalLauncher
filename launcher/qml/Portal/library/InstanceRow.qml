import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../instance/InstanceWords.js" as InstanceWords
import "LibraryColumns.js" as Columns

// One instance in the library's list view: a dense, scannable row. The columns
// are placed from the right edge, so they line up down the list and with ListHeader.
Item {
    id: row

    property var instance: null
    // The row the keyboard is on.
    property bool selected: false
    // Part of a selection of many, and whether a selection is being made (see InstanceCard).
    property bool picked: false
    property bool picking: false
    property bool dragging: false
    property bool menuOpen: false
    property bool focusRing: false

    signal clicked(int modifiers)
    signal menuRequested(real x, real y)

    // Same as on a card: a row that moves slides from where it was, a new one grows in.
    property real glide: 0
    property real glideY: 0
    property real born: 1

    function slideFrom(dx, dy) {
        glideY = dy
        glideAnimation.restart()
    }

    function popIn() {
        bornAnimation.restart()
    }

    // The keyboard, and so a controller, is on this row: it shows what hovering shows.
    readonly property bool keyed: selected && focusRing
    readonly property bool hot: hover.hovered || menuOpen || keyed
    readonly property bool active: instance !== null && (instance.running || instance.launching)
    readonly property LaunchState launch: LaunchState {
        instance: row.instance
    }
    readonly property bool ended: launch.phase === "failed" || launch.phase === "cancelled"

    // Where each column starts, from the right edge; ListHeader reads these.
    readonly property var columns: Columns.at(width)

    implicitHeight: 52
    visible: instance !== null
    opacity: born * (dragging ? 0.45 : 1)
    transform: Translate {
        y: row.glideY * row.glide
    }

    Accessible.role: Accessible.ListItem
    Accessible.name: instance ? instance.name : ""
    Accessible.description: instance ? (instance.versionKnown ? qsTr("Minecraft %1, %2").arg(instance.mcVersion).arg(instance.loader) : qsTr("Version unknown")) + (instance.needsAttention ? ". " + qsTr("Needs attention") : "") : ""
    Accessible.selected: selected || picked
    Accessible.onPressAction: row.clicked(0)

    NumberAnimation {
        id: glideAnimation
        target: row
        property: "glide"
        from: 1
        to: 0
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
    NumberAnimation {
        id: bornAnimation
        target: row
        property: "born"
        from: 0
        to: 1
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        acceptedModifiers: Qt.KeyboardModifierMask
        // What a double click does is a setting: start the game, or only open the page. The first
        // click of the two opens it at once, and the page then covers this; SecondPress catches the other.
        onTapped: eventPoint => {
            if (point.modifiers === Qt.NoModifier && !row.picking)
                SecondPress.expect(row.instance, eventPoint.scenePosition)
            row.clicked(point.modifiers)
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => row.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radius
        color: row.hot ? Theme.raised : "transparent"
        border.width: row.selected && row.focusRing ? 2 : row.selected || row.picked ? 1 : 0
        border.color: Theme.accent

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
    }

    Rectangle {
        id: tile
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 34
        height: 34
        radius: 8
        color: Theme.sunken

        Image {
            anchors.fill: parent
            anchors.margins: 4
            source: row.instance ? row.instance.icon : ""
            sourceSize: Qt.size(64, 64)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
        // Built only while they show, as on a compact tile.
        Loader {
            active: row.instance !== null && row.instance.running
            x: 26
            y: 26
            sourceComponent: Rectangle {
                width: 10
                height: 10
                radius: 5
                color: Theme.positive
                border.width: 2
                border.color: Theme.window
            }
        }
        // Picked: a mark on the corner of the icon, never in its place.
        Loader {
            active: row.picked || (row.picking && row.hot)
            x: -5
            y: -5
            sourceComponent: Rectangle {
                width: 16
                height: 16
                radius: 8
                color: row.picked ? Theme.accent : Theme.window
                border.width: row.picked ? 0 : 1.5
                border.color: Theme.lineStrong

                Icon {
                    x: 2.5
                    y: 2.5
                    visible: row.picked
                    name: "check"
                    size: 11
                    color: Theme.accentInk
                }
            }
        }
    }

    Label {
        id: nameLabel
        x: 56
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, Math.max(80, row.columns.version - x - marks.width - 24))
        text: row.instance ? row.instance.name : ""
        role: "strong"
    }

    Row {
        id: marks
        anchors.left: nameLabel.right
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6

        Icon {
            visible: row.instance !== null && row.instance.pinned
            name: "pin"
            size: 12
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            visible: row.instance !== null && row.instance.shareRole !== ""
            name: "users"
            size: 12
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            visible: row.instance !== null && row.instance.needsAttention
            name: "triangle-alert"
            size: 13
            color: Theme.warning
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: row.instance !== null && row.instance.updateCount > 0 && !row.active
            text: row.instance ? Format.count(row.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
            role: "meta"
            color: Theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        // The launch, said the way the card and the banner say it.
        Label {
            visible: row.instance !== null && (row.launch.starting || row.instance.fetching === true || row.ended)
            text: row.ended ? row.launch.word : row.launch.starting ? row.launch.stage : row.instance ? row.instance.stage : ""
            role: "caption"
            color: row.launch.phase === "failed" ? Theme.danger : Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: row.instance !== null && row.instance.running
            text: qsTr("Playing")
            role: "caption"
            color: Theme.positive
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // The last four weeks of play, aligned down the list, where the name leaves room for it.
    // The last four weeks, just before when it was last played: the two say the same thing.
    StatsSparkline {
        x: row.columns.played + row.columns.playedWidth - playedLabel.contentWidth - 10 - width
        width: implicitWidth
        height: 14
        anchors.verticalCenter: parent.verticalCenter
        visible: any && row.columns.played > 0 && x > (row.columns.size > 0 ? row.columns.size + row.columns.numberWidth + 12 : row.columns.played)
        values: {
            Stats.revision
            return row.instance ? Stats.recentDays(row.instance.instanceId, 28) : []
        }
    }

    Label {
        x: row.columns.version
        // An unknown version has no loader beside it, so it may use that column too.
        width: row.instance && !row.instance.versionKnown ? row.columns.loader + row.columns.loaderWidth - x : row.columns.versionWidth
        anchors.verticalCenter: parent.verticalCenter
        visible: row.columns.version > 0
        text: row.instance ? row.instance.mcVersion : ""
        role: "meta"
        color: row.instance && !row.instance.versionKnown ? Theme.danger : Theme.textMuted
    }
    Label {
        x: row.columns.loader
        width: row.columns.loaderWidth
        anchors.verticalCenter: parent.verticalCenter
        visible: row.columns.loader > 0 && row.instance !== null && row.instance.versionKnown
        text: row.instance ? row.instance.loader : ""
        role: "meta"
        color: row.instance ? Theme.loaderColor(row.instance.loader) : Theme.textDim
    }
    // Vanilla has no mods to count, and says so in its loader column already.
    Label {
        x: row.columns.mods
        width: row.columns.numberWidth
        anchors.verticalCenter: parent.verticalCenter
        visible: row.columns.mods > 0
        horizontalAlignment: Text.AlignRight
        text: !row.instance ? "" : row.instance.loader === "Vanilla" ? qsTr("None") : InstanceWords.count(row.instance.modCount)
        role: "small"
        tabular: true
        color: row.instance && row.instance.modCount > 0 ? Theme.textMuted : Theme.textDim
    }
    Item {
        x: row.columns.size
        width: row.columns.numberWidth
        height: parent.height
        visible: row.columns.size > 0

        Label {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: row.instance !== null && row.instance.size >= 0
            text: row.instance && row.instance.size >= 0 ? InstanceWords.bytes(row.instance.size) : ""
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
        // Still being measured: a still placeholder, the length of a size.
        Skeleton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: row.instance !== null && row.instance.size < 0
            width: 38
            height: 8
        }
    }
    Label {
        id: playedLabel
        x: row.columns.played
        width: row.columns.playedWidth
        anchors.verticalCenter: parent.verticalCenter
        visible: row.columns.played > 0
        horizontalAlignment: Text.AlignRight
        text: !row.instance ? "" : row.instance.lastPlayed > 0 ? Format.ago(row.instance.lastPlayed) : qsTr("Never")
        role: "small"
        color: row.instance && row.instance.lastPlayed > 0 ? Theme.textMuted : Theme.textDim
    }
    Label {
        x: row.columns.time
        width: row.columns.numberWidth
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignRight
        text: !row.instance ? "" : row.instance.playtime >= 60 ? Format.playtime(row.instance.playtime) : qsTr("None")
        role: "small"
        tabular: true
        color: row.instance && row.instance.playtime >= 60 ? Theme.textMuted : Theme.textDim
    }

    // Play sits in a column of its own at the right edge, so it never covers a fact.
    Loader {
        active: (row.hot && !row.picking) || row.active || row.ended
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: PlayButton {
            instance: row.instance
            extent: 32
        }
    }

    Loader {
        active: row.instance !== null && (row.launch.phase !== "idle" && row.launch.phase !== "running")
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        width: parent.width - 20
        height: 2
        sourceComponent: LaunchLine {
            instance: row.instance
        }
    }
    Loader {
        active: row.instance !== null && row.instance.fetching === true
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        sourceComponent: Rectangle {
            height: 2
            radius: 1
            width: (row.width - 20) * (row.instance ? row.instance.progress : 0)
            color: Theme.accent
        }
    }
}
