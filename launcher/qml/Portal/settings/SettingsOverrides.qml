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

    // The menu is put together from the list as it is when it opens. A list that changed
    // since means a menu to make again, not one to patch while the page is still being built.
    onListChanged: {
        if (listMenu.built !== null && !listMenu.opened) {
            listMenu.built.destroy()
            listMenu.built = null
        }
    }

    SettingsLink {
        id: opener
        objectName: "overrides-" + overrides.settingKey
        iconName: "split"
        trailingIconName: "chevron-down"
        tone: Theme.textMuted
        text: overrides.list.length === 1 ? qsTr("1 instance sets its own value") : qsTr("%1 instances set their own value").arg(overrides.list.length)
        onClicked: listMenu.popup(opener, 0, opener.height + 4)
    }

    LazyMenu {
        id: listMenu
        prebuild: false

        menu: Menu {
            id: body

            Component {
                id: instanceEntry

                MenuItem {
                    property var row: ({})

                    text: row.name ?? ""
                    shortcut: row.value ?? ""
                    iconName: "box"
                    onTriggered: SettingsUi.openInstanceRow(row.instanceId, overrides.settingKey)
                }
            }
            Component {
                id: divider

                MenuSeparator {}
            }
            Component {
                id: followEntry

                MenuItem {
                    objectName: "overridesFollow-" + overrides.settingKey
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

            // Made as children of the list that shows them, which is where the menu puts them anyway.
            Component.onCompleted: {
                for (const row of overrides.list)
                    body.addItem(instanceEntry.createObject(body.contentItem, { row: row }))
                body.addItem(divider.createObject(body.contentItem))
                body.addItem(followEntry.createObject(body.contentItem))
            }
        }
    }
}
