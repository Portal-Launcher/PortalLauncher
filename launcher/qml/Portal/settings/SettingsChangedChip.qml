import QtQuick
import Portal

// Under the section list: how many settings differ from their defaults, and a
// switch that shows only those.
Chip {
    id: chip

    property int total: 0

    objectName: "settingsChangedChip"
    text: qsTr("Changed")
    iconName: "rotate-ccw"
    count: total
    checked: SettingsUi.changedOnly
    onClicked: {
        SettingsUi.changedOnly = !SettingsUi.changedOnly
        checked = Qt.binding(() => SettingsUi.changedOnly)
    }

    Tip {
        text: qsTr("Show only settings that differ from their defaults")
        shown: chip.hovered || (Pad.active && chip.activeFocus)
    }
}
