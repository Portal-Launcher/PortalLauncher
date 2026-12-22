import QtQuick
import QtQuick.Templates as T
import Portal
import "../Format.js" as Format

// One screenshot in the gallery. What it is and what can be done with it at once shows under the
// pointer and under the keyboard; a favorite keeps its star.
Item {
    id: tile

    property var shot: null
    property bool starred: false
    property bool selected: false
    // Something is picked already, so a click picks as well and every tile shows its circle.
    property bool selecting: false
    property bool current: false
    property size decodeSize: Qt.size(480, 270)
    // A drag out of the window. The tab carries it: this tile can be gone before the pointer lets go.
    signal carryRequested()
    signal carryLeft()
    signal hovered()

    signal activated(int modifiers)
    signal checkRequested(int modifiers)
    signal starRequested()
    signal coverRequested()
    signal menuRequested(point at)

    readonly property bool hot: hover.hovered
    onHotChanged: if (hot && shot) hovered()
    readonly property bool told: hot || current

    visible: shot !== null
    scale: tap.pressed ? Theme.pressScaleLarge : 1

    Accessible.role: Accessible.Button
    // By the calendar, like the headings: 25 hours ago can be two days back.
    function when(ms) {
        const d = new Date(ms)
        const now = new Date()
        const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 86400000)
        if (days <= 0)
            return Format.ago(ms)
        const time = d.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        if (days === 1)
            return qsTr("Yesterday, %1").arg(time)
        //: Day, short month and time: "4 Dec, 18:30"
        return qsTr("%1 %2, %3").arg(d.getDate()).arg(Qt.locale().monthName(d.getMonth(), Locale.ShortFormat)).arg(time)
    }

    Accessible.name: shot ? qsTr("Screenshot, %1").arg(when(shot.taken)) + (shot.world.length > 0 ? ", " + shot.world : "") + (starred ? ", " + qsTr("favorite") : "") : ""
    Accessible.selected: selected
    Accessible.onPressAction: tile.activated(0)

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: tile.activated(point.modifiers)
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => tile.menuRequested(eventPoint.position)
    }

    // Out of the window as files: into a chat, a mail, a folder. Always a copy, the pictures stay here.
    DragHandler {
        id: pull
        target: null
        dragThreshold: 8
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onActiveChanged: {
            if (active)
                tile.carryRequested()
            else
                tile.carryLeft()
        }
    }

    Cover {
        anchors.fill: parent
        anchors.margins: tile.selected ? 6 : 0
        radius: Theme.radiusLg
        source: tile.shot ? tile.shot.thumbnail : ""
        decodeSize: tile.decodeSize
        zoom: tile.told && !tile.selected ? Theme.artZoom : 1
        scrim: tile.told ? 0.7 : 0

        Behavior on anchors.margins {
            NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
        }
        Behavior on zoom {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on scrim {
            NumberAnimation { duration: Theme.normal }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: tile.selected ? 2 : 1
        border.color: tile.selected ? Theme.accent : Theme.onArtRim
    }
    // Where the keyboard is; the accent colour says selected.
    Rectangle {
        visible: tile.current
        anchors.fill: parent
        anchors.margins: tile.selected ? 5 : 0
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 2
        border.color: Theme.text
    }

    // The circle that picks it.
    Loader {
        x: 8
        y: 8
        active: tile.shot !== null && (tile.told || tile.selecting)
        sourceComponent: T.AbstractButton {
            id: check
            objectName: "shotCheck"
            implicitWidth: 26
            implicitHeight: 26
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            // The tap says which keys were held; a click from elsewhere holds none.
            property int held: 0

            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("Select")
            Accessible.checked: tile.selected

            onClicked: {
                tile.checkRequested(held)
                held = 0
            }
            TapHandler {
                gesturePolicy: TapHandler.DragThreshold
                onPressedChanged: if (pressed) check.held = point.modifiers
            }

            background: Rectangle {
                radius: 13
                color: tile.selected ? Theme.accent : check.hovered ? Theme.artPlateHover : Theme.artPlate
                border.width: tile.selected ? 0 : 1.5
                border.color: check.hovered ? Theme.onArt : Theme.onArtLineStrong

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            contentItem: Item {
                Icon {
                    anchors.centerIn: parent
                    visible: tile.selected || check.hovered
                    name: "check"
                    size: 15
                    color: tile.selected ? Theme.accentInk : Theme.onArt
                }
            }
        }
    }

    Row {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 6
        spacing: 4

        Loader {
            active: tile.shot !== null && tile.hot && !tile.selecting
            sourceComponent: IconButton {
                extent: 30
                iconName: "image"
                onImage: true
                focusPolicy: Qt.NoFocus
                tip: qsTr("Use as cover")
                onClicked: tile.coverRequested()
            }
        }
        Loader {
            active: tile.shot !== null && (tile.starred || (tile.told && !tile.selecting))
            sourceComponent: IconButton {
                objectName: "shotStar"
                extent: 30
                iconName: "star"
                onImage: true
                iconColor: tile.starred ? Theme.warning : Theme.onArt
                focusPolicy: Qt.NoFocus
                tip: tile.starred ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                onClicked: tile.starRequested()
            }
        }
    }

    Loader {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // On the picture, which moves in when it is selected.
        anchors.margins: tile.selected ? 16 : 10
        anchors.bottomMargin: tile.selected ? 14 : 8
        active: tile.told && tile.shot !== null
        sourceComponent: Label {
            text: tile.shot ? tile.when(tile.shot.taken) + (tile.shot.world.length > 0 ? ", " + tile.shot.world : "") : ""
            role: "caption"
            color: Theme.onArt
        }
    }
}
