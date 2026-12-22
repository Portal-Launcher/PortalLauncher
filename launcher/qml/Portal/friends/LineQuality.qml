import QtQuick
import Portal

// How the line to a friend's PC is doing: which way it runs, how long the way there and back takes, and what is wrong
// when something is. `line` is { way, delay, busy, quiet } as the connection measures it; without one it takes no room.
Item {
    id: quality

    property var line: null
    // The other end, for the words.
    property string who: ""
    // Beside a name in a list there is only room for the bars and the number.
    property bool compact: false

    readonly property bool known: line !== null && line !== undefined && (line.way || "").length > 0
    readonly property int delay: known && line.delay !== undefined ? line.delay : -1
    readonly property bool quiet: known && line.quiet === true
    readonly property bool busy: known && line.busy === true
    // What a player notices: below 80 nothing, up to 160 a little in a fight, above that blocks come back.
    readonly property int bars: quiet ? 0 : delay < 0 ? 3 : delay < 80 ? 3 : delay < 160 ? 2 : 1
    readonly property color ink: quiet ? Theme.danger : busy || bars === 1 ? Theme.warning : Theme.textMuted

    readonly property string number: quiet ? qsTr("No answer") : delay < 0 ? "" : delay < 2 ? qsTr("1 ms") : qsTr("%1 ms").arg(delay)
    readonly property string wayWords: !known ? "" : line.way === "sameNetwork" ? qsTr("Same network") : line.way === "relayed" ? qsTr("Through a relay") : qsTr("Straight to %1").arg(who)
    readonly property string advice: quiet ? qsTr("Nothing is coming through right now. Portal keeps trying for a moment before it gives up.")
                                   : busy ? qsTr("The line got slower than it was. A download or a video call on either side is a common reason.")
                                   : bars === 1 ? (line.way === "relayed" ? qsTr("The way through the relay is long, so things in the world answer late.")
                                                                          : qsTr("It is a long way to %1, so things in the world answer late.").arg(who)) : ""
    readonly property string spoken: [wayWords, number, advice].filter(t => t.length > 0).join(". ")

    visible: known
    implicitWidth: compact ? first.width : 240
    implicitHeight: !known ? 0 : compact ? 18 : first.height + (more.visible ? more.height + 4 : 0)

    Accessible.role: Accessible.StaticText
    Accessible.name: spoken

    Row {
        id: first
        spacing: 6

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            size: 16
            name: quality.quiet ? "wifi-off" : quality.bars === 3 ? "signal-high" : quality.bars === 2 ? "signal-medium" : "signal-low"
            color: quality.ink
        }
        Label {
            visible: !quality.compact
            anchors.verticalCenter: parent.verticalCenter
            text: quality.wayWords
            role: "small"
            color: Theme.textMuted
        }
        Label {
            visible: quality.number.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: quality.number
            role: "small"
            tabular: true
            color: quality.ink
        }
    }
    Label {
        id: more
        visible: !quality.compact && quality.advice.length > 0
        y: first.height + 4
        width: parent.width
        text: quality.advice
        role: "small"
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        color: Theme.textMuted
    }
    HoverHandler {
        id: over
        enabled: quality.compact
    }
    Tip {
        shown: over.hovered
        text: quality.spoken
    }
}
