import QtQuick
import Portal
import "../Format.js" as Format

// How the last games ran, one bar a game: its frames a second, with the slow moments in the full tone at the foot. A bar
// that stands apart from the one before had something changed. Point at a bar, or use the arrow keys, to read it.
FocusScope {
    id: line

    // [{ at, fps, lowFps, freezes, minutes, changed }], oldest first.
    property var runs: []
    readonly property int n: runs.length
    readonly property real peak: runs.reduce((m, r) => Math.max(m, r.fps), 1)
    property int cursor: -1
    readonly property var picked: n > 0 ? runs[cursor >= 0 && cursor < n ? cursor : n - 1] : null

    function said(run) {
        const parts = [qsTr("%1 frames a second, %2 in the slow moments").arg(run.fps).arg(run.lowFps),
                       run.freezes > 0 ? qsTr("%Ln freezes", "", run.freezes) : qsTr("no freezes")]
        if (run.changed.length > 0)
            parts.push(qsTr("changed before it: %1").arg(run.changed))
        return qsTr("%1: %2").arg(Format.ago(run.at)).arg(parts.join(", "))
    }
    function step(delta) {
        cursor = Math.max(0, Math.min(n - 1, (cursor < 0 ? n - 1 : cursor) + delta))
        words.Accessible.announce(words.text)
    }

    implicitHeight: words.y + words.height
    height: implicitHeight
    activeFocusOnTab: visible
    onRunsChanged: cursor = -1
    onActiveFocusChanged: if (!activeFocus) cursor = -1

    Accessible.role: Accessible.StaticText
    Accessible.name: title.text + ". " + words.text
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    FocusRing {
        visible: line.activeFocus
        anchors.margins: -12
        ringRadius: Theme.radiusLg
    }
    Label {
        id: title
        text: qsTr("How it runs")
        role: "heading"
    }
    Row {
        id: bars
        y: title.height + 16
        height: 56

        Repeater {
            model: line.runs
            delegate: Item {
                id: bar
                required property var modelData
                required property int index
                readonly property bool apart: index > 0 && modelData.changed.length > 0
                readonly property bool on: line.cursor === index
                width: 18 + (apart ? 10 : 0)
                height: bars.height

                Rectangle {
                    anchors.bottom: parent.bottom
                    x: bar.apart ? 10 : 0
                    width: 14
                    height: Math.max(3, Math.round(parent.height * bar.modelData.fps / line.peak))
                    radius: 3
                    color: Theme.alpha(Theme.accent, bar.on ? 0.55 : 0.28)
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    x: bar.apart ? 10 : 0
                    width: 14
                    height: Math.max(3, Math.round(parent.height * bar.modelData.lowFps / line.peak))
                    radius: 3
                    color: Theme.accent
                }
                HoverHandler {
                    onHoveredChanged: {
                        if (hovered)
                            line.cursor = bar.index
                        else if (line.cursor === bar.index)
                            line.cursor = -1
                    }
                }
            }
        }
    }
    Label {
        id: words
        objectName: "runsSaid"
        y: bars.y + bars.height + 10
        width: parent.width
        text: line.picked ? line.said(line.picked) : ""
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }
}
