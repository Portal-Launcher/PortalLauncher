import QtQuick
import Portal

// A setting with a handful of exclusive options, all visible at once.
// options: [{ value, label, icon }]
SettingRow {
    id: row

    property var options: []
    property var value: store !== null && settingKey.length > 0 ? store[settingKey] : undefined
    property alias choiceName: choice.objectName

    signal picked(var value)

    defaultText: {
        if (store === null || store.defaults === undefined || settingKey.length === 0)
            return ""
        const hit = options.find(o => o.value === store.defaults[settingKey])
        return hit ? hit.label : ""
    }

    Segmented {
        id: choice
        options: row.options
        value: row.value
        onPicked: v => {
            value = Qt.binding(() => row.value)
            if (row.store !== null && row.settingKey.length > 0)
                row.store[row.settingKey] = v
            row.picked(v)
        }
    }
}
