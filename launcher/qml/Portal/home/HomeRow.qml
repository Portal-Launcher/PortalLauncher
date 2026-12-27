import QtQuick
import Portal

// One line in a Home list: the hover and keyboard highlight, and one click
// target for the whole line. Put the content inside.
Item {
    id: row

    // The keyboard position inside its list.
    property bool current: false
    property bool clickable: true
    // Something else fills it, a picture: no plate and no ring of its own.
    property bool plain: false
    // A control inside the row that handles its own clicks.
    property Item inner: null
    readonly property bool hot: hover.hovered
    readonly property bool down: tap.pressed
    default property alias content: slot.data

    signal activated()

    Accessible.onPressAction: row.activated()

    HoverHandler {
        id: hover
        cursorShape: row.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    TapHandler {
        id: tap
        enabled: row.clickable
        onTapped: eventPoint => {
            const c = row.inner
            if (c && c.visible) {
                const p = row.mapToItem(c, eventPoint.position)
                if (c.contains(p))
                    return
            }
            row.activated()
        }
    }

    Rectangle {
        visible: !row.plain
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radius
        color: row.clickable && row.hot ? (tap.pressed ? Theme.hover : Theme.raised) : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }

        FocusRing {
            anchors.margins: 0
            ringRadius: Theme.radius - 3
            visible: row.current
        }
    }

    Item {
        id: slot
        anchors.fill: parent
    }
}
