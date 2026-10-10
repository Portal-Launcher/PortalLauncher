import QtQuick
import Portal

// A setting that is a whole number, typed in. `unit` says what is counted.
SettingRow {
    id: row

    property int value: store !== null && settingKey.length > 0 ? Number(store[settingKey] ?? 0) : 0
    property int from: 0
    property int to: 999999
    property string unit: ""
    property real fieldWidth: 84
    property alias fieldName: field.objectName

    defaultText: store !== null && store.defaults !== undefined && settingKey.length > 0
                 ? (unit.length > 0 ? store.defaults[settingKey] + " " + unit : String(store.defaults[settingKey])) : ""

    TextField {
        id: field
        width: row.fieldWidth
        horizontalAlignment: TextInput.AlignHCenter
        text: row.value
        validator: IntValidator { bottom: row.from; top: row.to }
        invalid: !acceptableInput
        inputMethodHints: Qt.ImhDigitsOnly
        Accessible.name: row.label
        Accessible.description: qsTr("%1 to %2").arg(row.from).arg(row.to)
        onEditingFinished: {
            if (acceptableInput && row.store !== null)
                row.store[row.settingKey] = parseInt(text)
            text = Qt.binding(() => row.value)
        }

        Tip {
            text: qsTr("A whole number from %1 to %2").arg(row.from).arg(row.to)
            shown: field.invalid && (field.hovered || field.activeFocus)
        }
    }
    Label {
        visible: row.unit.length > 0
        anchors.verticalCenter: parent.verticalCenter
        text: row.unit
        role: "small"
        color: Theme.textMuted
    }
}
