import QtQuick
import Portal

// One line above the results of a search or the Changed filter: what it found,
// and a way back to everything.
Item {
    id: header

    // How many settings the filter left standing. A search lists them best first.
    property int shown: 0

    signal clearRequested()

    Label {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - clearFilter.width - 12
        text: {
            const n = header.shown
            if (SettingsUi.searching)
                return n === 1 ? qsTr("1 setting matches \"%1\"").arg(SettingsUi.settledQuery.trim())
                               : qsTr("%1 settings match \"%2\"").arg(n).arg(SettingsUi.settledQuery.trim())
            return n === 1 ? qsTr("1 setting differs from its default") : qsTr("%1 settings differ from their defaults").arg(n)
        }
        color: Theme.textMuted
    }
    Button {
        id: clearFilter
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        variant: "ghost"
        size: "sm"
        iconName: "x"
        text: qsTr("Show everything")
        onClicked: header.clearRequested()
    }
}
