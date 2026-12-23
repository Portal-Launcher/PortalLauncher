import QtQuick
import Portal

// A solid piece standing out of the page: the body of every button. Light from above catches its
// top edge, and under its face you see its side. Held, the face goes in over that side; what is
// working stays in. Nothing glows, nothing lifts, nothing changes size: a button only ever moves
// the way a button does.
Item {
    id: block

    property color face: Theme.piece
    property color lit: Theme.pieceLit
    property color side: Theme.pieceSide
    property real radius: Theme.radiusPiece
    // The four corners, for a piece that is cut in two (Play and its arrow).
    property real leftRadius: radius
    property real rightRadius: radius
    property int depth: Theme.depth
    property bool down: false
    // Level with the page: a piece that is off.
    property bool level: false

    // How far in the face is, for what stands on it to move with it.
    property real travel: down && !level ? depth - 1 : 0
    Behavior on travel {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }
    readonly property real faceHeight: height - (level ? 0 : depth)

    // The side
    Rectangle {
        visible: !block.level
        y: block.travel + 1
        width: parent.width
        height: parent.height - y
        topLeftRadius: block.leftRadius
        bottomLeftRadius: block.leftRadius
        topRightRadius: block.rightRadius
        bottomRightRadius: block.rightRadius
        color: block.side
    }
    // The top edge, and the face a pixel below it
    Rectangle {
        visible: !block.level
        y: block.travel
        width: parent.width
        height: block.faceHeight
        topLeftRadius: block.leftRadius
        bottomLeftRadius: block.leftRadius
        topRightRadius: block.rightRadius
        bottomRightRadius: block.rightRadius
        color: block.down ? Theme.mix(block.lit, block.face, 0.65) : block.lit

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }
    Rectangle {
        y: block.level ? 0 : block.travel + 1
        width: parent.width
        height: block.level ? parent.height : block.faceHeight - 1
        topLeftRadius: block.leftRadius
        bottomLeftRadius: block.leftRadius
        topRightRadius: block.rightRadius
        bottomRightRadius: block.rightRadius
        color: block.face

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }
}
