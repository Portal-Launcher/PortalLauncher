import QtQuick
import QtQuick.Templates as T
import Portal

// One choice in the cape picker: the outside of a cape, or an empty tile for no cape.
T.AbstractButton {
    id: swatch

    property url file
    property string name
    property bool selected: false

    readonly property bool none: file.toString().length === 0

    implicitWidth: 42
    implicitHeight: 60
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.RadioButton
    Accessible.name: name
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
            visible: swatch.visualFocus
        }
    }

    contentItem: Item {
        // The outer face of the cape is the 10 by 16 block at (1, 1) of the sheet.
        Image {
            anchors.centerIn: parent
            width: 30
            height: 48
            visible: !swatch.none
            source: swatch.file
            sourceClipRect: Qt.rect(1, 1, 10, 16)
            smooth: false
            asynchronous: true
        }
        Icon {
            anchors.centerIn: parent
            visible: swatch.none
            name: "ban"
            size: 16
            color: swatch.selected ? Theme.text : Theme.textDim
        }
    }

    Tip {
        text: swatch.name
        shown: swatch.hovered && !swatch.down
    }
}
