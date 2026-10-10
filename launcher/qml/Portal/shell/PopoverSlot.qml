import QtQuick

// Holds a popover that hangs under a top bar button, and builds it the first
// time the button is pressed. Fill the button with it, so the popover is placed
// against the button.
Loader {
    id: slot

    property string file: ""
    readonly property bool showing: item !== null && item.visible

    function toggle() {
        active = true
        if (item.opened)
            item.close()
        else
            item.open()
    }

    anchors.fill: parent
    active: false
    source: active ? file : ""
}