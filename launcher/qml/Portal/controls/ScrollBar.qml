import QtQuick
import QtQuick.Templates as T
import Portal

T.ScrollBar {
    id: bar

    // Keeps the thumb showing while there is more to scroll to. Lists in
    // dialogs use it so a list that runs past the edge reads as scrollable.
    property bool persistent: false

    implicitWidth: orientation === Qt.Vertical ? 12 : 100
    implicitHeight: orientation === Qt.Vertical ? 100 : 12
    padding: 3
    minimumSize: 0.06
    visible: policy !== T.ScrollBar.AlwaysOff && size < 1.0

    contentItem: Rectangle {
        implicitWidth: 6
        implicitHeight: 6
        radius: 3
        color: bar.pressed ? Theme.textMuted : bar.hovered ? Theme.textDim : bar.persistent ? Theme.textDisabled : Theme.lineStrong
        opacity: bar.active || bar.hovered || bar.persistent ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow }
        }
        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }
}
