import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import Portal.Skin

// One saved skin in the library: the figure rendered once, its name underneath.
Item {
    id: card

    property var skin: null
    property url capeFile
    property string capeName
    property bool selected: false
    property bool wearing: false
    property bool menuOpen: false
    property bool keyboardFocus: false   // the grid has the keyboard

    signal picked()
    signal wearRequested()
    signal menuRequested(real x, real y)

    readonly property bool hot: hover.hovered || menuOpen
    readonly property real previewHeight: height - 54

    visible: skin !== null
    scale: tap.pressed ? 0.985 : 1

    Accessible.role: Accessible.Button
    Accessible.name: skin ? skin.name : ""
    Accessible.description: skin ? (wearing ? qsTr("Wearing now. ") : "") + (skin.slim ? qsTr("Slim arms") : qsTr("Classic arms")) : ""

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        onTapped: card.picked()
        onDoubleTapped: card.wearRequested()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            card.picked()
            card.menuRequested(eventPoint.position.x, eventPoint.position.y)
        }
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
        border.width: card.selected ? 2 : 1
        border.color: card.selected ? Theme.accent : card.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Rectangle {
        x: 2
        y: 2
        width: parent.width - 4
        height: card.previewHeight
        topLeftRadius: Theme.radiusLg - 2
        topRightRadius: Theme.radiusLg - 2
        color: Theme.sunken
    }

    // Drawn once and left alone. It only renders again while the card turns on hover.
    SkinView {
        id: figure
        x: 2
        y: 8
        width: parent.width - 4
        height: card.previewHeight - 10
        source: card.skin ? card.skin.file : ""
        slim: card.skin ? card.skin.slim : false
        capeSource: card.capeFile
        pose: "stand"
        paused: true
        pitch: 7
        yaw: card.hot ? -26 : 24
        fadeDuration: Theme.reduceMotion ? 0 : 140
        holdPrevious: false
        shadowColor: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.3)

        Behavior on yaw {
            NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    StatusPill {
        visible: card.wearing
        x: 10
        y: 10
        text: qsTr("Wearing")
        iconName: "check"
        tone: "#ffffff"
    }

    Loader {
        active: card.hot
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        sourceComponent: IconButton {
            extent: 30
            iconName: "ellipsis"
            iconColor: "#ffffff"
            onImage: true
            tip: qsTr("More")
            onClicked: {
                card.picked()
                card.menuRequested(card.width - 38, 42)
            }
        }
    }

    Label {
        x: 12
        y: card.previewHeight + 9
        width: parent.width - 24
        text: card.skin ? card.skin.name : ""
        role: "strong"
        font.weight: Font.DemiBold
    }
    Label {
        x: 12
        y: card.previewHeight + 30
        width: parent.width - 24
        text: card.skin ? (card.skin.slim ? qsTr("Slim") : qsTr("Classic")) + (card.capeName.length > 0 ? "  /  " + card.capeName : "") : ""
        role: "meta"
        color: Theme.textDim
    }

    FocusRing {
        anchors.fill: body
        visible: card.keyboardFocus && card.selected
        ringRadius: Theme.radiusLg
    }
}
