import QtQuick
import QtQuick.Templates as T
import Portal

// One color to pick up again: a recent one, or one already in the skin.
T.AbstractButton {
    id: swatch

    property color tone
    property bool selected: false

    implicitWidth: 22
    implicitHeight: 22
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? 0.92 : hovered ? 1.12 : 1
    z: hovered ? 1 : 0

    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Color %1").arg(String(tone).toUpperCase())
    Accessible.onPressAction: swatch.click()

    Keys.onReturnPressed: swatch.click()
    Keys.onEnterPressed: swatch.click()

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    background: Rectangle {
        radius: 5
        color: swatch.tone
        border.width: swatch.selected ? 2 : 1
        border.color: swatch.selected ? Theme.text : Theme.lineStrong

        FocusRing {
            visible: swatch.visualFocus
            ringRadius: 5
        }
    }
}
