import QtQuick
import Portal
import "Compare.js" as Compare

// One number of two players, or one of their first times: what it is, yours, theirs, how they share it, and who is ahead
// by how much. Whoever has more is in full ink; the other is still there to read.
Item {
    id: tile

    property var about: ({})
    property string them
    property color myInk: Theme.accent
    property color theirInk: Theme.inkPale
    property bool picked: false
    property bool ringed: false        // the keyboard is on it

    readonly property bool first: about.kind === "first"
    readonly property bool wide: about.kind === "hours"
    readonly property bool both: about.me !== null && about.me !== undefined && about.them !== null && about.them !== undefined

    signal pointed()
    signal pressed()

    implicitHeight: wide ? (both ? 102 : 88) : !both ? (first ? 112 : 104) : first ? 132 : 138

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("%1. You: %2. %3: %4.").arg(about.name).arg(about.mineFull || qsTr("not shown")).arg(them).arg(about.theirsFull || qsTr("not shown"))
    Accessible.description: edge.text

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: tile.picked ? Theme.raised : Theme.surface
        border.width: 1
        border.color: tile.picked ? Theme.lineStrong : Theme.line
        Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.fast } }
        FocusRing {
            visible: tile.ringed
            ringRadius: Theme.radiusLg
        }
    }
    HoverHandler {
        onHoveredChanged: if (hovered) tile.pointed()
    }
    TapHandler {
        onTapped: tile.pressed()
    }

    component Side: Item {
        id: side
        property bool mine: true
        readonly property bool leads: tile.about.lead === (mine ? "me" : "them")
        readonly property string says: (mine ? tile.about.mine : tile.about.theirs) || ""
        // Both sides of a tile write on the same two lines, whatever stands there.
        readonly property int line: tile.wide ? 38 : 21
        height: tile.wide ? 44 : 25

        Label {
            id: whose
            y: side.line - baselineOffset
            x: !side.mine && tile.wide ? side.width - width : 0
            width: Math.min(implicitWidth, side.width * 0.42)
            text: side.mine ? qsTr("You") : tile.them
            color: side.leads || !tile.about.lead ? Theme.text : Theme.textMuted
        }
        Label {
            id: amount
            readonly property real room: side.width - whose.width - 10
            y: side.line - baselineOffset
            width: Math.min(implicitWidth, room)
            x: tile.wide ? (side.mine ? whose.width + 12 : side.width - whose.width - 12 - width) : side.width - width
            text: side.says.length > 0 ? side.says : qsTr("Not shown")
            role: tile.first || side.says.length === 0 ? "strong" : "display"
            font.capitalization: Font.MixedCase
            font.pixelSize: tile.first || side.says.length === 0 ? 13 : tile.wide ? 32 : 20
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 11
            // All of them change at once, so they are written the way that costs least.
            renderType: Text.QtRendering
            tabular: true
            color: side.says.length === 0 ? Theme.textDim : side.leads || !tile.about.lead ? Theme.text : Theme.textMuted
        }
    }

    Label {
        id: heading
        x: 16
        y: 13
        width: parent.width - 32 - (tile.first ? 52 : 0)
        text: tile.about.name || ""
        role: "strong"
        color: Theme.textMuted
    }
    Image {
        visible: tile.first
        anchors.right: parent.right
        anchors.rightMargin: 12
        y: 8
        width: 42
        height: 42
        source: tile.first ? "../images/firsts/" + tile.about.first + ".webp" : ""
        sourceSize: Qt.size(160, 160)
        mipmap: true
        asynchronous: true
        scale: tile.picked && !Theme.reduceMotion ? 1.12 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    }
    Side {
        x: 16
        y: tile.wide ? 32 : tile.first ? 50 : 38
        width: tile.wide ? parent.width / 2 - 28 : parent.width - 32
    }
    Side {
        mine: false
        x: tile.wide ? parent.width / 2 + 12 : 16
        y: tile.wide ? 32 : tile.first ? 74 : 63
        width: tile.wide ? parent.width / 2 - 28 : parent.width - 32
    }
    // How the two share what they have together. Against nothing it says nothing.
    Item {
        id: bar
        visible: !tile.first && tile.both && (tile.about.me > 0 || tile.about.them > 0)
        x: 16
        y: tile.wide ? 80 : 97
        width: parent.width - 32
        height: 5
        readonly property real target: visible ? tile.about.me / (tile.about.me + tile.about.them) : 0.5
        property real share: target
        Behavior on share {
            enabled: !Theme.reduceMotion
            NumberAnimation { duration: 320; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        readonly property int cut: share <= 0 ? 0 : share >= 1 ? width : Math.max(4, Math.min(width - 4, Math.round(width * share)))
        Rectangle {
            width: Math.max(0, bar.cut - (bar.cut < bar.width ? 1 : 0))
            height: parent.height
            radius: 2
            color: tile.myInk
        }
        Rectangle {
            x: bar.cut + (bar.cut > 0 ? 1 : 0)
            width: Math.max(0, bar.width - x)
            height: parent.height
            radius: 2
            color: tile.theirInk
            opacity: 0.7
        }
    }
    Label {
        id: edge
        x: 16
        y: tile.wide ? 88 : 108
        width: parent.width - 32
        visible: !tile.wide
        text: Compare.edge(tile.about, tile.them)
        role: "small"
        color: Theme.textMuted
    }
}
