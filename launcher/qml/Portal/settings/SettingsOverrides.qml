import QtQuick
import Portal
import Portal.Backend

// Says how far a default reaches: which instances set their own value for it,
// with a way to bring them back in line. Hidden when every instance follows.
Item {
    id: overrides

    property string settingKey
    readonly property var list: Settings.overrides[settingKey] || []

    visible: list.length > 0
    width: parent ? parent.width : 0
    implicitHeight: visible ? 22 : 0

    SettingsLink {
        id: opener
        objectName: "overrides-" + overrides.settingKey
        iconName: "split"
        trailingIconName: "chevron-down"
        tone: Theme.textMuted
        text: overrides.list.length === 1 ? qsTr("1 instance sets its own value") : qsTr("%1 instances set their own value").arg(overrides.list.length)
        onClicked: listMenu.popup(opener, 0, opener.height + 4)
    }

    Menu {
        id: listMenu

        Instantiator {
            model: overrides.list

            delegate: MenuItem {
                required property var modelData
                text: modelData.name
                shortcut: modelData.value
                iconName: "box"
                onTriggered: SettingsUi.openInstance(modelData.instanceId)
            }
            onObjectAdded: (index, object) => listMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => listMenu.removeItem(object)
        }
        MenuSeparator {}
        MenuItem {
            text: overrides.list.length === 1 ? qsTr("Make it follow the default") : qsTr("Make all of them follow the default")
            iconName: "undo-2"
            onTriggered: {
                const key = overrides.settingKey
                const before = Settings.overrides
                Settings.clearOverrides(key)
                SettingsUi.offerUndo(qsTr("Every instance now follows the default"), () => Settings.overrides = before)
            }
        }
    }
}
