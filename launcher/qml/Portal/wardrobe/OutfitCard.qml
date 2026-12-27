import QtQuick
import Portal
import Portal.Backend

// A saved combination of skin, arm style and cape. A click shows it on the stage, as on every shelf here; its button wears it.
Item {
    id: card

    property var outfit: null
    property var skin: null          // the outfit's skin record
    property url capeFile
    property string capeName
    property var instanceNames: []   // instances that switch to this outfit at launch
    property bool wearing: false
    property bool selected: false    // it is what the stage shows
    property bool applying: false
    property bool menuOpen: false

    signal picked()
    signal wearRequested()
    signal menuRequested(real x, real y)

    // The keyboard on the card, or on its menu button, shows what the pointer would.
    readonly property bool hot: hover.hovered || menuOpen || Pad.within(card)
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

    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) card.wearRequested() }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) card.wearRequested() }
    Keys.onSpacePressed: event => { if (!event.isAutoRepeat) card.wearRequested() }
    Keys.onMenuPressed: card.menuRequested(card.width - 38, 42)

    Accessible.role: Accessible.Button
    Accessible.name: outfit ? outfit.name : ""
    Accessible.description: launchLine.length > 0 ? qsTr("Worn when you launch %1").arg(launchLine) : ""
    Accessible.onPressAction: card.picked()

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
        onTapped: eventPoint => card.menuRequested(eventPoint.position.x, eventPoint.position.y)
    }

    SoftShadow {
        anchors.fill: body
        offset.y: 10
        radius: body.radius
        blur: 26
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
        border.width: card.selected ? 2 : 1
        border.color: card.selected ? Theme.accent : card.hot ? Theme.lineStrong : Theme.line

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
        width: 88
        height: parent.height - 16
        radius: Theme.radius
        color: Theme.sunken

        // Turning (on hover) shows the back, where the cape is.
        StillFigure {
            anchors.fill: parent
            anchors.topMargin: 3
            file: card.skin ? card.skin.file : ""
            slim: card.outfit ? card.outfit.slim : false
            cape: card.capeFile
            shadow: false
            turnedYaw: 150
            turned: card.hot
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
            text: (card.skin ? card.skin.name : qsTr("Skin was deleted")) + (card.capeName.length > 0 ? ", " + card.capeName : "")
            role: "small"
            color: Theme.textMuted
        }
        Label {
            width: parent.width
            // Tying an outfit to an instance is only offered where the backend does it at launch.
            visible: Wardrobe.canTieOutfits !== false && card.launchLine.length > 0
            text: qsTr("Worn when you launch %1").arg(card.launchLine)
            role: "meta"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
        Item {
            width: parent.width
            height: 34

            Button {
                objectName: card.outfit ? "wearOutfit-" + card.outfit.outfitId : ""
                y: 6
                visible: !card.wearing
                size: "sm"
                iconName: "shirt"
                text: qsTr("Wear")
                enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading && card.skin !== null
                busy: card.applying
                onClicked: card.wearRequested()
            }
            Row {
                y: 6
                height: 28
                spacing: 6
                visible: card.wearing

                Icon {
                    name: "check"
                    size: 15
                    color: Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Wearing")
                    role: "small"
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    Item {
        anchors.right: parent.right
        anchors.rightMargin: 8
        y: 8
        width: 30
        height: 30

        Loader {
            anchors.fill: parent
            active: card.hot
            sourceComponent: IconButton {
                extent: 30
                iconName: "ellipsis"
                tip: qsTr("More")
                onClicked: card.menuRequested(card.width - 38, 42)
            }
        }
    }
}
