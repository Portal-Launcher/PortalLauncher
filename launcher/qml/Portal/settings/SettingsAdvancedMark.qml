import QtQuick
import Portal

// The one small mark an advanced row carries, right after its name. The same
// glyph sits beside the Advanced settings switch, which is where people learn
// what it means.
Item {
    id: mark

    property bool dim: false

    implicitWidth: 14
    implicitHeight: 14

    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Advanced setting")

    HoverHandler {
        id: hover
    }

    Icon {
        anchors.centerIn: parent
        name: "wrench"
        size: 12
        color: mark.dim ? Theme.textDisabled : Theme.textDim
    }

    Tip {
        text: qsTr("Advanced setting")
        shown: hover.hovered
    }
}
