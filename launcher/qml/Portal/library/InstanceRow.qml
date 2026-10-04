import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// One instance in the library's list view: a dense, scannable row.
Item {
    id: row

    property var instance: null
    property bool selected: false
    property bool menuOpen: false
    property bool focusRing: false

    signal opened()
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

    readonly property bool hot: hover.hovered || menuOpen
    readonly property bool active: instance !== null && (instance.running || instance.launching)

    implicitHeight: 52
    visible: instance !== null
    opacity: born
    transform: Translate {
        y: row.glideY * row.glide
    }

    Accessible.role: Accessible.ListItem
    Accessible.name: instance ? instance.name : ""
    Accessible.description: instance ? (instance.versionKnown ? qsTr("Minecraft %1, %2").arg(instance.mcVersion).arg(instance.loader) : qsTr("Version unknown")) + (instance.needsAttention ? ". " + qsTr("Needs attention") : "") : ""
    Accessible.selected: selected
    Accessible.onPressAction: row.opened()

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
        onTapped: row.opened()
        // What a double click does is a setting: start the game, or only open the page
        // (which the first click of the two has already done).
        onDoubleTapped: {
            if (Settings.doubleClickAction === "play")
                Library.launch(row.instance)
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
        border.width: row.selected ? (row.focusRing ? 2 : 1) : 0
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
        Rectangle {
            visible: row.instance !== null && row.instance.running
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: -2
            width: 10
            height: 10
            radius: 5
            color: Theme.positive
            border.width: 2
            border.color: Theme.window
        }
    }

    Label {
        id: nameLabel
        x: 56
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, row.width * 0.36)
        text: row.instance ? row.instance.name : ""
        role: "strong"
    }

    Row {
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
            visible: row.instance !== null && row.instance.updateCount > 0
            text: row.instance ? Format.count(row.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
            role: "meta"
            color: Theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: row.instance !== null && row.instance.launching
            text: row.instance ? row.instance.stage : ""
            role: "caption"
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // Columns, right aligned so they line up down the list
    Label {
        x: row.width - 520
        // An unknown version has no loader beside it, so it may use that column too.
        width: row.instance && !row.instance.versionKnown ? 150 : 70
        anchors.verticalCenter: parent.verticalCenter
        visible: row.width > 760
        text: row.instance ? row.instance.mcVersion : ""
        role: "meta"
        color: Theme.textMuted
    }
    Label {
        x: row.width - 440
        width: 80
        anchors.verticalCenter: parent.verticalCenter
        visible: row.width > 680
        text: row.instance ? row.instance.loader : ""
        role: "meta"
        color: row.instance ? Theme.loaderColor(row.instance.loader) : Theme.textDim
    }
    Label {
        x: row.width - 350
        width: 70
        anchors.verticalCenter: parent.verticalCenter
        visible: row.width > 900
        horizontalAlignment: Text.AlignRight
        text: row.instance && row.instance.modCount > 0 ? row.instance.modCount : ""
        role: "small"
        tabular: true
        color: Theme.textMuted
    }
    Label {
        x: row.width - 262
        width: 110
        anchors.verticalCenter: parent.verticalCenter
        visible: row.width > 600
        horizontalAlignment: Text.AlignRight
        text: row.instance ? Format.ago(row.instance.lastPlayed) : ""
        role: "small"
        color: Theme.textMuted
    }
    Label {
        x: row.width - 140
        width: 60
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignRight
        text: row.instance && row.instance.playtime >= 60 ? Format.playtime(row.instance.playtime) : ""
        role: "small"
        tabular: true
        color: Theme.textMuted
    }

    Loader {
        active: row.hot || row.active
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: PlayButton {
            instance: row.instance
            extent: 32
        }
    }

    Rectangle {
        visible: row.instance !== null && row.instance.launching
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        height: 2
        radius: 1
        width: (parent.width - 20) * (row.instance ? row.instance.progress : 0)
        color: Theme.accent
    }
}
