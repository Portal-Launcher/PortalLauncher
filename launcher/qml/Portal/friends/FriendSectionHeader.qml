import QtQuick
import Portal

// "In game now 2", "Online 3", "Offline 5". Click to fold the section away.
Item {
    id: header

    property string title
    property int count: 0
    property bool folded: false
    property bool current: false
    property bool live: false
    // Requests is a heading only; the friend sections fold.
    property bool foldable: true
    property string glyph: ""

    signal toggled()

    implicitHeight: 40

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
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 9
        spacing: 8

        Icon {
            visible: header.foldable || header.glyph.length > 0
            name: header.foldable ? "chevron-down" : header.glyph
            size: 14
            color: hover.hovered && header.foldable ? Theme.text : Theme.textDim
            rotation: header.foldable && header.folded ? -90 : 0
            anchors.verticalCenter: parent.verticalCenter

            Behavior on rotation {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        Rectangle {
            visible: header.live
            width: 6
            height: 6
            radius: 3
            color: Theme.magenta
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.title
            role: "title"
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: header.count
            role: "small"
            tabular: true
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Rectangle {
        anchors.left: row.right
        anchors.leftMargin: 14
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: row.verticalCenter
        height: 1
        color: Theme.line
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
