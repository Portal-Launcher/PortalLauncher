import QtQuick
import Portal

// "Playing 2", "Online 3", "Offline 5". Click to fold the section away.
Item {
    id: header

    property string title
    property int count: 0
    property bool folded: false
    property bool current: false
    // Requests is a heading only; the friend sections fold.
    property bool foldable: true
    property string glyph: ""

    signal toggled()

    implicitHeight: 42

    Accessible.role: foldable ? Accessible.Button : Accessible.Heading
    Accessible.name: qsTr("%1, %2").arg(title).arg(count)
    Accessible.description: !foldable ? "" : folded ? qsTr("Collapsed") : qsTr("Expanded")
    Accessible.onPressAction: if (foldable) header.toggled()

    HoverHandler {
        id: hover
        enabled: header.foldable
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: header.foldable
        onTapped: header.toggled()
    }

    Row {
        id: row
        x: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        spacing: 8

        Label {
            text: header.title
            role: "title"
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.count
            role: "title"
            font.weight: Font.Normal
            tabular: true
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            visible: header.foldable || header.glyph.length > 0
            opacity: !header.foldable || header.folded || header.current || hover.hovered ? 1 : 0
            name: header.foldable ? "chevron-down" : header.glyph
            size: 14
            color: hover.hovered && header.foldable ? Theme.text : Theme.textDim
            rotation: header.foldable && header.folded ? -90 : 0
            anchors.verticalCenter: parent.verticalCenter

            Behavior on rotation {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
    }

    FocusRing {
        anchors.fill: parent
        anchors.topMargin: 6
        anchors.bottomMargin: 2
        anchors.leftMargin: 3
        anchors.rightMargin: 3
        visible: header.current
    }
}
