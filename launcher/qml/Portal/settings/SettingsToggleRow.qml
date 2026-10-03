import QtQuick
import Portal

// A setting that is simply on or off. Clicking anywhere on the row flips it.
SettingRow {
    id: row

    property bool checked: store !== null && settingKey.length > 0 ? store[settingKey] : false
    // For a long run of switches that sits next to a main button: the on state
    // stays readable without every row shouting in the accent color.
    property bool quiet: false
    property alias switchName: toggleSwitch.objectName

    // Emitted after the store was written, for rows that need to do more.
    signal flipped(bool on)

    toggle: toggleSwitch
    defaultText: store !== null && store.defaults !== undefined && settingKey.length > 0 ? (store.defaults[settingKey] ? qsTr("on") : qsTr("off")) : ""

    Switch {
        id: toggleSwitch
        quiet: row.quiet
        checked: row.checked
        Accessible.name: row.label
        Accessible.description: row.description
        onToggled: {
            const on = checked
            checked = Qt.binding(() => row.checked)
            if (row.store !== null && row.settingKey.length > 0)
                row.store[row.settingKey] = on
            row.flipped(on)
        }
    }
}
