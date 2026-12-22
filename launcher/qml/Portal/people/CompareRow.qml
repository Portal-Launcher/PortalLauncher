import QtQuick
import Portal

// One number of two players: yours on the left, theirs on the right, each with a bar out of the middle. Whoever has more
// is in the light of their own skin, the other is still there to read.
Item {
    id: row

    property var about: ({})
    property color myTone: Theme.accent
    property color theirTone: Theme.accent
    property string them
    property color quiet: Theme.textMuted
    property bool picked: false
    property bool ringed: false        // the keyboard is on it
    property real grow: 1              // the bars coming out of the middle, 0 to 1

    readonly property bool first: about.kind === "first"
    readonly property int middle: Math.round(Math.max(152, Math.min(210, width * 0.35)))
    readonly property int half: Math.round((width - 24) / 2) - 2

    signal pointed()
    signal pressed()

    implicitHeight: first ? 88 : 54

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("%1. You: %2. %3: %4.").arg(about.name).arg(about.mineFull || qsTr("not shown")).arg(them).arg(about.theirsFull || qsTr("not shown"))

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.alpha(Theme.text, row.picked ? 0.065 : 0)
        Behavior on color { enabled: !Theme.reduceMotion; ColorAnimation { duration: Theme.fast } }
    }
    FocusRing {
        visible: row.ringed
        anchors.margins: -1
    }

    HoverHandler {
        onHoveredChanged: if (hovered) row.pointed()
    }
    TapHandler {
        onTapped: row.pressed()
    }

    component Side: Item {
        id: side
        property bool mine: true
        readonly property bool leads: row.about.lead === (mine ? "me" : "them")
        readonly property var amount: mine ? row.about.me : row.about.them
        readonly property string says: (mine ? row.about.mine : row.about.theirs) || ""
        readonly property color tone: mine ? row.myTone : row.theirTone
        // Nobody ahead: both stand in their own light, a little lower.
        readonly property color ink: leads ? tone : row.about.lead ? row.quiet : Theme.mix(tone, Theme.text, 0.25)

        width: row.half
        height: row.height
        x: mine ? 12 : row.width - width - 12

        Label {
            x: side.mine ? 0 : side.width - width
            width: Math.round((row.width - 24 - row.middle) / 2)
            y: row.first ? 0 : 5
            height: row.first ? parent.height : 28
            horizontalAlignment: side.mine ? Text.AlignLeft : Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            text: side.says
            role: row.first ? "strong" : "display"
            font.pixelSize: row.first ? 14 : row.about.year === true ? 18 : 21
            font.capitalization: Font.MixedCase
            // All of them change at once, so they are written the way that costs least, and only a long one is made to fit.
            renderType: Text.QtRendering
            fontSizeMode: side.says.length > 11 ? Text.HorizontalFit : Text.FixedSize
            minimumPixelSize: 11
            color: side.ink
        }
        Rectangle {
            // Against nothing a bar says nothing.
            visible: !row.first && row.about.me !== null && row.about.them !== null
            property real share: row.about.most > 0 ? (side.amount || 0) / row.about.most : 0
            Behavior on share {
                enabled: !Theme.reduceMotion
                NumberAnimation { duration: 320; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
            width: share > 0 ? Math.max(4, Math.round(row.half * share * row.grow)) : 0
            height: 7
            radius: 2
            x: side.mine ? side.width - width : 0
            y: 38
            color: side.leads || !row.about.lead ? side.tone : Theme.mix(side.tone, Theme.window, Theme.dark ? 0.46 : 0.3)
        }
    }
    Side {}
    Side { mine: false }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: row.first ? 8 : 11
        width: row.middle - 12
        spacing: 4

        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: row.first
            width: 48
            height: 48
            source: row.first ? "../images/firsts/" + row.about.first + ".webp" : ""
            sourceSize: Qt.size(160, 160)
            mipmap: true
            asynchronous: true
            scale: row.picked && !Theme.reduceMotion ? 1.12 : 1
            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: row.about.name || ""
            role: "strong"
            font.pixelSize: 14
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 10
            color: row.picked ? Theme.text : Theme.textMuted
        }
    }
}
