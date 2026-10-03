import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend
import Portal.Skin

// A saved combination of skin, arm style and cape. One click wears it.
Item {
    id: card

    property var outfit: null
    property var skin: null          // the outfit's skin record
    property url capeFile
    property string capeName
    property var instanceNames: []   // instances that switch to this outfit at launch
    property bool wearing: false
    property bool applying: false
    property bool menuOpen: false

    signal wearRequested()
    signal menuRequested(real x, real y)

    readonly property bool hot: hover.hovered || menuOpen
    readonly property string launchLine: {
        if (instanceNames.length === 0)
            return ""
        if (instanceNames.length === 1)
            return instanceNames[0]
        return qsTr("%1 and %2 more").arg(instanceNames[0]).arg(instanceNames.length - 1)
    }

    visible: outfit !== null
    scale: tap.pressed ? 0.985 : 1
    activeFocusOnTab: true

    Keys.onReturnPressed: card.wearRequested()
    Keys.onEnterPressed: card.wearRequested()
    Keys.onSpacePressed: card.wearRequested()
    Keys.onMenuPressed: card.menuRequested(card.width - 38, 42)

    Accessible.role: Accessible.Button
    Accessible.name: outfit ? qsTr("Wear outfit %1").arg(outfit.name) : ""
    Accessible.description: launchLine.length > 0 ? qsTr("Worn when you launch %1").arg(launchLine) : ""

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        onTapped: card.wearRequested()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => card.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    RectangularShadow {
        anchors.fill: body
        offset.y: 10
        radius: body.radius
        blur: 26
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
        border.color: card.wearing ? Theme.accentLine : card.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: card.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    Rectangle {
        id: well
        x: 8
        y: 8
        width: 64
        height: parent.height - 16
        radius: Theme.radius
        color: Theme.sunken

        SkinView {
            anchors.fill: parent
            anchors.topMargin: 3
            source: card.skin ? card.skin.file : ""
            slim: card.outfit ? card.outfit.slim : false
            capeSource: card.capeFile
            pose: "stand"
            paused: true
            pitch: 7
            yaw: card.hot ? 150 : 24
            shadow: false
            fadeDuration: Theme.reduceMotion ? 0 : 140
            holdPrevious: false

            Behavior on yaw {
                NumberAnimation { duration: Theme.slow * 2; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }

    Column {
        anchors.left: well.right
        anchors.leftMargin: 14
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        Label {
            // The name stops short of the corner, where the menu button sits.
            width: parent.width - 28
            text: card.outfit ? card.outfit.name : ""
            role: "strong"
            font.weight: Font.DemiBold
        }
        Label {
            width: parent.width
            text: (card.skin ? card.skin.name : qsTr("Skin was deleted")) + (card.capeName.length > 0 ? "  /  " + card.capeName : "")
            role: "small"
            color: Theme.textMuted
        }
        Row {
            width: parent.width
            topPadding: 2
            spacing: 5

            Icon {
                visible: card.launchLine.length > 0
                name: "play"
                size: 11
                color: Theme.accentText
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - (card.launchLine.length > 0 ? 16 : 0)
                text: card.launchLine.length > 0 ? card.launchLine : qsTr("Not tied to an instance")
                role: "meta"
                color: card.launchLine.length > 0 ? Theme.textMuted : Theme.textDim
            }
        }
    }

    Item {
        anchors.right: parent.right
        anchors.rightMargin: 8
        y: 8
        width: 30
        height: 30

        Spinner {
            anchors.centerIn: parent
            visible: card.applying
            running: card.applying
            size: 16
        }
        Icon {
            anchors.centerIn: parent
            visible: card.wearing && !card.applying && !card.hot
            name: "check"
            size: 16
            color: Theme.accentText
        }
        Loader {
            anchors.fill: parent
            active: card.hot && !card.applying
            sourceComponent: IconButton {
                extent: 30
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: card.menuRequested(card.width - 38, 42)
            }
        }
    }
}
