import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// One saved skin on the shelf. At rest it is a picture drawn once by the
// stage's renderer. Under the pointer the same figure comes alive in its
// place and turns to follow the pointer across the card.
Item {
    id: card

    property var skin: null
    property url capeFile
    property string capeName
    property bool selected: false
    property bool wearing: false
    property bool marked: false          // one of several picked for the same action
    property bool marking: false         // some card is marked, so a click marks instead of picking
    property bool menuOpen: false
    property bool keyboardFocus: false   // the grid has the keyboard, and it is on this card

    signal picked(int modifiers)
    signal wearRequested()
    signal menuRequested(real x, real y)
    signal favoriteToggled()

    // The keyboard on the card lifts it as the pointer does. The live figure stays the pointer's:
    // the card under the keyboard is the one on the stage already.
    readonly property bool hot: hover.hovered || menuOpen || keyboardFocus
    readonly property real previewHeight: height - 50
    readonly property bool favorite: skin ? skin.favorite === true : false
    readonly property real restYaw: 24
    readonly property real restPitch: 7

    visible: skin !== null
    scale: tap.pressed ? 0.985 : 1

    Accessible.role: Accessible.Button
    Accessible.name: skin ? skin.name : ""
    Accessible.description: skin ? (wearing ? qsTr("Wearing now. ") : "") + (favorite ? qsTr("Favourite. ") : "")
                                   + (skin.slim ? qsTr("Slim arms") : qsTr("Classic arms")) : ""
    Accessible.onPressAction: card.picked(0)

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
        onHoveredChanged: {
            if (hovered)
                linger.stop()
            else if (live.active)
                linger.restart()
        }
    }
    TapHandler {
        id: tap
        acceptedModifiers: Qt.KeyboardModifierMask
        onTapped: (eventPoint, button) => card.picked(point.modifiers)
        onDoubleTapped: card.wearRequested()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => {
            if (!card.marked)
                card.picked(0)
            card.menuRequested(eventPoint.position.x, eventPoint.position.y)
        }
    }

    // The live figure stays long enough after the pointer leaves to turn back to where its picture stands.
    Timer {
        id: linger
        interval: 520
    }

    transform: Translate {
        y: card.hot ? -3 : 0
        Behavior on y {
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    SoftShadow {
        anchors.fill: body
        offset.y: 12
        radius: body.radius
        blur: 30
        color: Theme.shadowLow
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
        border.width: card.selected || card.marked ? 2 : 1
        border.color: card.selected || card.marked ? Theme.accent : card.hot ? Theme.lineStrong : Theme.line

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
        color: card.marked ? Theme.accentWash : Theme.sunken

        // The floor the stage has, as one flat step, so a card reads as a small stage.
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: Math.round(parent.height * 0.17)
            color: Theme.dark ? Theme.surface : Theme.raised
            opacity: card.marked ? 0.5 : 1
        }
    }

    StillFigure {
        id: figure
        x: 2
        y: 6
        width: parent.width - 4
        height: card.previewHeight - 8
        file: card.skin ? card.skin.file : ""
        slim: card.skin ? card.skin.slim : false
        cape: card.capeFile
        yaw: card.restYaw
        pitch: card.restPitch
        opacity: live.showing ? 0 : 1
    }

    Loader {
        id: live

        readonly property bool showing: item !== null && item.status === SkinView.Ready

        x: figure.x
        y: figure.y
        width: figure.width
        height: figure.height
        active: (hover.hovered || linger.running) && card.skin !== null && figure.ready && !Theme.reduceMotion
        sourceComponent: SkinView {
            source: card.skin ? card.skin.file : ""
            capeSource: card.capeFile
            slim: card.skin ? card.skin.slim : false
            pose: "idle"
            yaw: card.restYaw
            pitch: card.restPitch
            homeYaw: card.restYaw
            homePitch: card.restPitch
            holdPrevious: false
            fadeDuration: 0
            shadowColor: figure.shadowColor
            rimColor: Theme.dark ? Theme.mix(Theme.text, Theme.accent, 0.35) : Theme.surface
            attended: hover.hovered

            // Faces the pointer: left of the card turns it one way, right the other.
            readonly property real aim: hover.hovered ? card.restYaw - 4 + (hover.point.position.x / Math.max(1, card.width) - 0.5) * -86 : card.restYaw
            onAimChanged: turnTo(aim, card.restPitch)
        }
    }

    // Low on the picture, where it covers shins instead of a face.
    StatusPill {
        visible: card.wearing
        x: 8
        y: card.previewHeight - height - 6
        text: qsTr("Wearing")
        iconName: "check"
        tone: Theme.onArt
    }

    // Top right: the tick of a marked card, otherwise the star, and the menu while the pointer is here.
    Row {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 6
        spacing: 0

        Loader {
            active: card.hot || card.favorite
            visible: !card.marking
            sourceComponent: IconButton {
                objectName: card.skin ? "star-" + card.skin.skinId : ""
                extent: 28
                iconSize: 15
                iconName: "star"
                active: card.favorite
                tip: card.favorite ? qsTr("Remove from favourites") : qsTr("Add to favourites")
                onClicked: card.favoriteToggled()
            }
        }
        Loader {
            active: card.hot && !card.marking
            visible: active
            sourceComponent: IconButton {
                extent: 28
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: {
                    // From the keyboard the card is already the picked one.
                    if (!card.keyboardFocus)
                        card.picked(0)
                    card.menuRequested(card.width - 38, 42)
                }
            }
        }
        Rectangle {
            visible: card.marking
            width: 22
            height: 22
            radius: 6
            color: card.marked ? Theme.accent : Theme.surface
            border.width: card.marked ? 0 : 1
            border.color: Theme.lineStrong

            Icon {
                anchors.centerIn: parent
                visible: card.marked
                name: "check"
                size: 14
                color: Theme.accentInk
            }
        }
    }

    Label {
        x: 12
        y: card.previewHeight + 8
        width: parent.width - 24
        text: card.skin ? card.skin.name : ""
        role: "strong"
        font.weight: Font.DemiBold
    }
    // Arms, then the cape as a small swatch of itself; its name too when the card has
    // the room for all of it, never a name cut in half.
    Row {
        id: meta
        x: 12
        y: card.previewHeight + 28
        width: parent.width - 24
        height: 16
        spacing: 7

        Label {
            id: arms
            text: card.skin ? (card.skin.slim ? qsTr("Slim") : qsTr("Classic")) : ""
            role: "meta"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Image {
            visible: String(card.capeFile).length > 0
            width: 9
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            source: visible ? "image://capeface/" + encodeURIComponent(card.capeFile) : ""
            sourceSize: Qt.size(10, 16)
            smooth: false
            asynchronous: true
        }
        Label {
            visible: card.capeName.length > 0 && arms.implicitWidth + 16 + 7 + implicitWidth <= meta.width
            text: card.capeName
            role: "meta"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    FocusRing {
        anchors.fill: body
        visible: card.keyboardFocus
        ringRadius: Theme.radiusLg
    }
}
