import QtQuick
import Portal

// Shows the key a binding has. A press makes it listen, and the next key or
// mouse button becomes the binding, as on the game's own controls screen.
// Escape, or a click somewhere else, leaves it as it was.
FocusScope {
    id: root

    // InstanceOptions, the setting in the file, its key in words and its name.
    property var options: null
    property string optionKey: ""
    property string shown: ""
    property string label: ""

    property bool listening: false

    signal picked(string name)

    implicitWidth: 190
    implicitHeight: Theme.controlHeight

    function take(name) {
        listening = false
        button.forceActiveFocus()
        if (name.length > 0)
            picked(name)
    }

    onEnabledChanged: if (!enabled) listening = false

    Button {
        id: button
        anchors.fill: parent
        focus: true
        text: root.listening ? qsTr("Press a key") : root.shown
        variant: root.listening ? "primary" : "secondary"
        onClicked: {
            root.listening = true
            ear.forceActiveFocus()
        }
        Accessible.name: root.listening ? qsTr("Press a key for %1").arg(root.label) : qsTr("%1: %2").arg(root.label).arg(root.shown)
    }

    Item {
        id: ear
        anchors.fill: parent
        visible: root.listening

        onActiveFocusChanged: if (!activeFocus) root.listening = false

        // Every key is the binding's now, also the ones that are shortcuts elsewhere.
        Keys.onShortcutOverride: event => event.accepted = true
        Keys.onPressed: event => {
            event.accepted = true
            if (event.isAutoRepeat)
                return
            if (event.key === Qt.Key_Escape)
                root.take("")
            else
                root.take(root.options.keyPressed(root.optionKey, event.key, event.modifiers, event.nativeScanCode))
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onPressed: mouse => root.take(root.options.mousePressed(root.optionKey, mouse.button))
            onWheel: wheel => wheel.accepted = true
        }
    }
}
