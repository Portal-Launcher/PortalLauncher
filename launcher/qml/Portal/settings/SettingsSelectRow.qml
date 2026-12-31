import QtQuick
import Portal

// A setting picked from a list too long to show at once.
// options: [{ value, label }]
SettingRow {
    id: row

    property var options: []
    property var value: store !== null && settingKey.length > 0 ? store[settingKey] : undefined
    property bool searchable: false
    property string searchPlaceholder: qsTr("Search")
    property real selectWidth: 220
    property real listWidth: 0
    property alias selectName: select.objectName

    signal picked(var value, var before)

    function indexOfValue(v) {
        for (let i = 0; i < options.length; i++) {
            if (options[i].value === v)
                return i
        }
        return -1
    }

    defaultText: {
        if (store === null || store.defaults === undefined || settingKey.length === 0)
            return ""
        const i = indexOfValue(store.defaults[settingKey])
        return i >= 0 ? options[i].label : ""
    }

    Select {
        id: select
        width: Math.min(row.selectWidth, row.width - 32)
        model: row.options
        textRole: "label"
        searchable: row.searchable
        searchPlaceholder: row.searchPlaceholder
        popupWidth: row.listWidth
        currentIndex: row.indexOfValue(row.value)
        Accessible.name: row.label
        Accessible.description: displayText
        onActivated: index => {
            const v = row.options[index].value
            const before = row.value
            currentIndex = Qt.binding(() => row.indexOfValue(row.value))
            if (row.store !== null && row.settingKey.length > 0)
                row.store[row.settingKey] = v
            row.picked(v, before)
        }
    }
}
