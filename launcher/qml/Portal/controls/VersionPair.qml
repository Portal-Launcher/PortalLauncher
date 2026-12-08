import QtQuick
import Portal

// An old version and a new one, in the room a line has. The new one is why the line is there, so it
// keeps its width first. Each gives way from the middle, where two builds of a mod differ least, and
// the whole names are said on hover and to a screen reader. Without an old one it is just the new.
Item {
    id: pair

    property string from: ""
    property string to: ""
    // The names as the site gives them, when what is shown was boiled down.
    property string fromFull: ""
    property string toFull: ""
    property real room: 400
    property string role: "meta"
    property color fromColor: Theme.textMuted
    property color toColor: Theme.text

    readonly property bool cut: fromText.truncated || toText.truncated
    readonly property bool boiled: (fromFull.length > 0 && fromFull !== from) || (toFull.length > 0 && toFull !== to)
    readonly property real arrowRoom: from.length > 0 ? 24 : 0
    readonly property real toWidth: Math.max(0, Math.min(toText.implicitWidth, Math.max(room * 0.55, room - arrowRoom - fromText.implicitWidth), room - arrowRoom))
    readonly property real fromWidth: from.length > 0 ? Math.max(0, Math.min(fromText.implicitWidth, room - arrowRoom - toWidth)) : 0

    implicitWidth: fromWidth + arrowRoom + toWidth
    implicitHeight: Math.max(fromText.implicitHeight, toText.implicitHeight)
    width: implicitWidth
    height: implicitHeight

    Accessible.role: Accessible.StaticText
    Accessible.name: from.length > 0 ? qsTr("From %1 to %2").arg(fromFull || from).arg(toFull || to) : (toFull || to)

    Label {
        id: fromText
        visible: pair.from.length > 0
        anchors.verticalCenter: parent.verticalCenter
        width: pair.fromWidth
        text: pair.from
        role: pair.role
        font.capitalization: Font.MixedCase
        elide: Text.ElideMiddle
        color: pair.fromColor
    }
    Icon {
        visible: pair.from.length > 0
        x: pair.fromWidth + 6
        anchors.verticalCenter: parent.verticalCenter
        name: "arrow-right"
        size: 12
        color: Theme.textDim
    }
    Label {
        id: toText
        x: pair.fromWidth + pair.arrowRoom
        anchors.verticalCenter: parent.verticalCenter
        width: pair.toWidth
        text: pair.to
        role: pair.role
        font.capitalization: Font.MixedCase
        elide: Text.ElideMiddle
        color: pair.toColor
    }

    HoverHandler {
        id: hover
    }
    Tip {
        text: !(pair.cut || pair.boiled) ? "" : pair.from.length > 0 ? qsTr("%1  to  %2").arg(pair.fromFull || pair.from).arg(pair.toFull || pair.to) : (pair.toFull || pair.to)
        shown: hover.hovered
    }
}
