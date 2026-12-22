import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// One instance in the library's compact view: no cover, just what tells it apart,
// so a big library fits on a screen. Same states as the card, said in fewer pixels.
Item {
    id: tile

    property var instance: null
    property bool selected: false
    property bool picked: false
    property bool picking: false
    property bool dragging: false
    property bool menuOpen: false
    property bool focusRing: false

    signal clicked(int modifiers)
    signal menuRequested(real x, real y)

    // Same as a card: it slides to a new place, and grows in when it is new.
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

    // The keyboard, and so a controller, is on this tile: it shows what hovering shows.
    readonly property bool keyed: selected && focusRing
    readonly property bool hot: hover.hovered || menuOpen || keyed
    readonly property bool offering: hot && !picking
    readonly property LaunchState launch: LaunchState {
        instance: tile.instance
    }
    readonly property bool active: launch.busy
    readonly property bool ended: launch.phase === "failed" || launch.phase === "cancelled"

    implicitHeight: 64
    visible: instance !== null
    scale: tap.pressed ? Theme.pressScaleLarge : 1
    opacity: born * (dragging ? 0.45 : 1)
    transform: Translate {
        x: tile.glideX * tile.glide
        y: tile.glideY * tile.glide
    }

    Accessible.role: Accessible.Button
    Accessible.name: instance ? instance.name : ""
    Accessible.description: instance ? (instance.versionKnown ? qsTr("Minecraft %1, %2").arg(instance.mcVersion).arg(instance.loader) : qsTr("Version unknown")) + (instance.needsAttention ? ". " + qsTr("Needs attention") : "") : ""
    Accessible.selected: selected || picked
    Accessible.onPressAction: tile.clicked(0)

    NumberAnimation {
        id: glideAnimation
        target: tile
        property: "glide"
        from: 1
        to: 0
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
    NumberAnimation {
        id: bornAnimation
        target: tile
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
            if (point.modifiers === Qt.NoModifier && !tile.picking)
                SecondPress.expect(tile.instance, eventPoint.scenePosition)
            tile.clicked(point.modifiers)
        }
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => tile.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: Theme.radiusLg
        color: tile.hot ? Theme.raised : Theme.surface
        border.width: tile.picked ? 2 : 1
        border.color: tile.selected || tile.picked ? Theme.accent : tile.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Rectangle {
        id: icon
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 40
        radius: 9
        color: Theme.sunken

        Image {
            anchors.fill: parent
            anchors.margins: 5
            source: tile.instance ? tile.instance.icon : ""
            sourceSize: Qt.size(64, 64)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
        // The marks below are built only while they show: a compact view puts a hundred
        // tiles on screen, and hardly any of them is running or picked.
        Loader {
            active: tile.instance !== null && tile.instance.running
            x: 31
            y: 31
            sourceComponent: Rectangle {
                width: 11
                height: 11
                radius: 5.5
                color: Theme.positive
                border.width: 2
                border.color: Theme.surface
            }
        }
        Loader {
            active: tile.picked || (tile.picking && tile.hot)
            x: -6
            y: -6
            sourceComponent: Rectangle {
                width: 18
                height: 18
                radius: 9
                color: tile.picked ? Theme.accent : Theme.window
                border.width: tile.picked ? 0 : 1.5
                border.color: Theme.lineStrong

                Icon {
                    x: 3
                    y: 3
                    visible: tile.picked
                    name: "check"
                    size: 12
                    color: Theme.accentInk
                }
            }
        }
    }

    Column {
        x: 64
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - (side.visible ? side.width + 18 : 12)
        spacing: 3

        Label {
            width: parent.width
            text: tile.instance ? tile.instance.name : ""
            role: "strong"
            font.weight: Font.DemiBold
        }
        Row {
            spacing: 8

            // While a launch is under way, or just ended, the line says that instead.
            Label {
                visible: tile.launch.starting || tile.ended || (tile.instance !== null && tile.instance.fetching === true)
                text: tile.ended ? tile.launch.word : tile.launch.starting ? tile.launch.stage : tile.instance ? tile.instance.stage : ""
                role: "meta"
                color: tile.launch.phase === "failed" ? Theme.danger : Theme.textMuted
            }
            Label {
                visible: !tile.launch.starting && !tile.ended && !(tile.instance !== null && tile.instance.fetching === true)
                text: tile.instance ? tile.instance.mcVersion : ""
                role: "meta"
                color: tile.instance && !tile.instance.versionKnown ? Theme.danger : Theme.textMuted
            }
            Label {
                visible: !tile.launch.starting && !tile.ended && tile.instance !== null && tile.instance.versionKnown
                text: tile.instance ? tile.instance.loader : ""
                role: "meta"
                color: tile.instance ? Theme.loaderColor(tile.instance.loader) : Theme.textDim
            }
        }
    }

    // The right edge: what wants attention at rest, Play under the pointer or during a launch.
    Loader {
        id: side
        active: !play.active && tile.instance !== null && (tile.instance.updateCount > 0 || tile.instance.needsAttention || tile.instance.pinned || tile.instance.shareRole !== "")
        visible: active
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: Row {
            spacing: 6

            Icon {
                visible: tile.instance !== null && tile.instance.pinned
                name: "pin"
                size: 12
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: tile.instance !== null && tile.instance.shareRole !== ""
                name: "users"
                size: 12
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: tile.instance !== null && tile.instance.needsAttention
                name: "triangle-alert"
                size: 13
                color: Theme.warning
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                visible: tile.instance !== null && tile.instance.updateCount > 0
                text: tile.instance ? Format.count(tile.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
                role: "meta"
                color: Theme.text
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    Loader {
        id: play
        active: tile.offering || tile.active || tile.ended
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: PlayButton {
            instance: tile.instance
            extent: 34
        }
    }

    Loader {
        active: tile.instance !== null && tile.launch.phase !== "idle" && tile.launch.phase !== "running"
        x: 1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        width: parent.width - 2
        height: 3
        sourceComponent: LaunchLine {
            instance: tile.instance
        }
    }

    Loader {
        active: tile.focusRing && tile.selected
        anchors.fill: body
        sourceComponent: FocusRing {
            ringRadius: Theme.radiusLg
            visible: true
        }
    }
}
