import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import "../Format.js" as Format

// One instance in the library grid: cover art on top, identity underneath.
Item {
    id: card

    property var instance: null
    property bool selected: false
    property bool menuOpen: false

    signal opened()
    signal menuRequested(real x, real y)

    readonly property bool hot: hover.hovered || menuOpen
    readonly property real coverHeight: Math.round(width * 9 / 16)
    readonly property bool active: instance !== null && (instance.running || instance.launching)

    implicitHeight: coverHeight + 64
    visible: instance !== null
    scale: tap.pressed ? 0.985 : 1

    Accessible.role: Accessible.Button
    Accessible.name: instance ? instance.name : ""
    Accessible.description: instance ? qsTr("Minecraft %1, %2").arg(instance.mcVersion).arg(instance.loader) : ""

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        onTapped: card.opened()
        onDoubleTapped: Library.launch(card.instance)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => card.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    transform: Translate {
        y: card.hot ? -3 : 0
        Behavior on y {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    RectangularShadow {
        anchors.fill: body
        offset.y: 12
        radius: body.radius
        blur: 30
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.5 : 0.18)
        opacity: card.hot ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.normal }
        }
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: Theme.radiusLg
        color: card.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: card.selected ? Theme.accent : card.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Cover {
        id: cover
        x: 1
        y: 1
        width: parent.width - 2
        height: card.coverHeight
        topRadius: Theme.radiusLg - 1
        bottomRadius: 0
        source: card.instance ? card.instance.cover : ""
        pixelated: true
        decodeSize: Qt.size(384, 216)
        zoom: card.hot ? 1.06 : 1.0
        scrim: card.hot ? 0.55 : 0.12

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on scrim {
            NumberAnimation { duration: Theme.normal }
        }
    }

    // Status, top left of the cover
    Row {
        x: 10
        y: 10
        spacing: 6

        StatusPill {
            visible: card.instance !== null && card.instance.running
            text: qsTr("Playing")
            tone: Theme.positive
            pulsing: true
        }
        StatusPill {
            visible: card.instance !== null && card.instance.updateCount > 0 && !card.active
            text: card.instance ? Format.count(card.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
            tone: "#ffffff"
            iconName: "arrow-up"
        }
        StatusPill {
            visible: card.instance !== null && card.instance.shareRole !== ""
            text: ""
            tone: "#ffffff"
            iconName: "users"
        }
        StatusPill {
            visible: card.instance !== null && card.instance.pinned
            text: ""
            tone: "#ffffff"
            iconName: "pin"
        }
    }
    // Launch progress along the bottom edge of the cover
    Rectangle {
        visible: card.instance !== null && card.instance.launching
        x: 1
        y: card.coverHeight - 2
        height: 3
        width: (parent.width - 2) * (card.instance ? card.instance.progress : 0)
        color: Theme.accent

        Behavior on width {
            NumberAnimation { duration: 120 }
        }
    }

    Loader {
        id: actions
        active: card.hot || card.active
        anchors.fill: cover
        sourceComponent: Item {
            opacity: 0
            Component.onCompleted: opacity = 1

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }

            IconButton {
                visible: card.hot
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                extent: 30
                iconName: "ellipsis"
                iconColor: "#ffffff"
                onImage: true
                tip: qsTr("More")
                onClicked: card.menuRequested(x, y + height + 4)
            }

            Label {
                visible: card.instance !== null && card.instance.launching
                anchors.left: parent.left
                anchors.leftMargin: 64
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                text: card.instance ? card.instance.stage : ""
                role: "caption"
                color: "#ffffff"
            }

            PlayButton {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                onArt: true
                instance: card.instance
                visible: card.hot || card.active
            }
        }
    }

    // Identity row under the cover
    Rectangle {
        id: tile
        x: 12
        y: card.coverHeight + 12
        width: 40
        height: 40
        radius: 9
        color: Theme.sunken

        Image {
            anchors.fill: parent
            anchors.margins: 5
            source: card.instance ? card.instance.icon : ""
            sourceSize: Qt.size(64, 64)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            smooth: true
        }
    }

    Label {
        x: 62
        y: card.coverHeight + 13
        width: parent.width - x - 12
        text: card.instance ? card.instance.name : ""
        role: "strong"
        font.weight: Font.DemiBold
    }

    Row {
        id: meta
        x: 62
        y: card.coverHeight + 36
        spacing: 8

        Label {
            text: card.instance ? card.instance.mcVersion : ""
            role: "meta"
            color: Theme.textMuted
        }
        Label {
            text: card.instance ? card.instance.loader : ""
            role: "meta"
            color: card.instance ? Theme.loaderColor(card.instance.loader) : Theme.textDim
        }
    }

    Label {
        anchors.right: parent.right
        anchors.rightMargin: 12
        y: card.coverHeight + 36
        visible: meta.x + meta.width + width + 20 < card.width
        text: card.instance ? (card.instance.lastPlayed > 0 ? Format.ago(card.instance.lastPlayed) : qsTr("New")) : ""
        role: "meta"
        color: Theme.textDim
    }

    FocusRing {
        anchors.fill: body
        visible: card.activeFocus && card.selected
        ringRadius: Theme.radiusLg
    }
}
