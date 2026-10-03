import QtQuick
import Portal

// Tooltip for the control it sits in. Give it text and bind `shown` to the
// owner's hovered state. It costs nothing until it shows: the popup itself
// is shared (see TipHost).
Item {
    id: tip

    property string text: ""
    property string shortcut: ""
    property bool shown: false
    // Where it appears relative to the owner: bottom, top or right
    property string side: "bottom"

    function sync() {
        if (!parent)
            return
        if (shown && text.length > 0)
            TipHost.request(parent, text, shortcut, side)
        else
            TipHost.release(parent)
    }

    visible: false
    width: 0
    height: 0
    onShownChanged: sync()
    onTextChanged: if (shown) sync()
    Component.onDestruction: if (parent) TipHost.release(parent)
}
