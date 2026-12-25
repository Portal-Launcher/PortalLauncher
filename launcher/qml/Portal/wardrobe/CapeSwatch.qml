import QtQuick
import QtQuick.Templates as T
import Portal

// One choice in the cape picker: the outside of a cape, or an empty tile for no cape.
T.AbstractButton {
    id: swatch

    property url file
    property string name
    property string about            // what the cape was given for
    property bool selected: false
    property bool worn: false        // the cape on the account right now
    property bool current: false     // where the keyboard is, in a grid that moves it for us
    property bool showTip: true

    readonly property bool none: file.toString().length === 0

    implicitWidth: 42
    implicitHeight: 60
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.RadioButton
    Accessible.name: worn ? qsTr("%1, on your account").arg(name) : name
    Accessible.description: about
    Accessible.checked: selected
    Accessible.onPressAction: swatch.click()

    Keys.onReturnPressed: swatch.click()
    Keys.onEnterPressed: swatch.click()

    background: Rectangle {
        radius: Theme.radius
        color: swatch.down ? Theme.pressed : swatch.hovered ? Theme.hover : Theme.raised
        border.width: swatch.selected ? 2 : 1
        border.color: swatch.selected ? Theme.accent : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: swatch.visualFocus || swatch.current
        }
    }

    contentItem: Item {
        // The outer face of the cape is the 10 by 16 block at (1, 1) of the sheet.
        Image {
            anchors.centerIn: parent
            width: 30
            height: 48
            visible: !swatch.none
            // The outside of the cape, cut out for us at whatever size the cape was drawn, hard pixels kept.
            source: swatch.none ? "" : "image://capeface/" + encodeURIComponent(swatch.file)
            smooth: false
            mipmap: false
            asynchronous: true
        }
        Icon {
            anchors.centerIn: parent
            visible: swatch.none
            name: "ban"
            size: 16
            color: swatch.selected ? Theme.text : Theme.textDim
        }
        Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 3
            width: 14
            height: 14
            radius: 7
            color: Theme.accent
            visible: swatch.selected && !swatch.none
            Icon { anchors.centerIn: parent; name: "check"; size: 10; color: Theme.accentInk }
        }
        // A small mark for the cape the account wears, whether or not it is the one picked here.
        Rectangle {
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: 3
            width: 14
            height: 14
            radius: 7
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
            visible: swatch.worn
            Icon { anchors.centerIn: parent; name: "shirt"; size: 9; color: Theme.text }
        }
    }

    Tip {
        text: (swatch.worn ? qsTr("%1, on your account").arg(swatch.name) : swatch.name) + (swatch.about.length > 0 ? "\n" + swatch.about : "")
        // The cape's name is said nowhere else, so the keyboard on it shows it too.
        shown: swatch.showTip && (swatch.hovered || swatch.visualFocus) && !swatch.down
    }
}
