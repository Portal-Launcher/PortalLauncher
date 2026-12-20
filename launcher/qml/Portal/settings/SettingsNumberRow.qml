import QtQuick
import Portal

// A setting that is a whole number, typed in. `unit` says what is counted.
SettingRow {
    id: row

    property int value: store !== null && settingKey.length > 0 ? Number(store[settingKey] ?? 0) : 0
    property int from: 0
    property int to: 999999
    property string unit: ""
    property real fieldWidth: 64
    property alias fieldName: field.objectName

    defaultText: store !== null && store.defaults !== undefined && settingKey.length > 0
                 ? (unit.length > 0 ? store.defaults[settingKey] + " " + unit : String(store.defaults[settingKey])) : ""

    TextField {
        id: field
        width: row.fieldWidth + (row.unit.length > 0 ? suffix.width + 8 : 0)
        rightPadding: row.unit.length > 0 ? suffix.width + 19 : 11
        horizontalAlignment: row.unit.length > 0 ? TextInput.AlignRight : TextInput.AlignHCenter
        text: row.value
        validator: IntValidator { bottom: row.from; top: row.to }
        invalid: !acceptableInput
        inputMethodHints: Qt.ImhDigitsOnly
        Accessible.name: row.label
        Accessible.description: qsTr("%1 to %2").arg(row.from).arg(row.to)
        // A field that will not take what is typed says so under the row while it is typed,
        // and again when it is left: the old number comes back, and the row says which.
        onTextChanged: {
            if (activeFocus)
                row.refusedText = acceptableInput ? "" : qsTr("A whole number from %1 to %2.").arg(row.from).arg(row.to)
        }
        onActiveFocusChanged: {
            if (activeFocus || acceptableInput)
                return
            row.refusedText = text.trim().length === 0 ? qsTr("A number is needed here, from %1 to %2. It stays at %3.").arg(row.from).arg(row.to).arg(row.value)
                                                       : qsTr("%1 is not a whole number from %2 to %3. It stays at %4.").arg(text.trim()).arg(row.from).arg(row.to).arg(row.value)
            text = Qt.binding(() => row.value)
        }
        onEditingFinished: {
            if (acceptableInput && row.store !== null) {
                row.store[row.settingKey] = Number.fromLocaleString(Qt.locale(validator.locale), text)
                row.refusedText = ""
            }
            text = Qt.binding(() => row.value)
        }

        // The unit sits inside the field, so every number row ends on the same edge.
        Label {
            id: suffix
            visible: row.unit.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 11
            anchors.verticalCenter: parent.verticalCenter
            text: row.unit
            role: "small"
            color: Theme.textDim
        }

        Tip {
            text: qsTr("A whole number from %1 to %2").arg(row.from).arg(row.to)
            shown: field.invalid && (field.hovered || field.activeFocus)
        }
    }
}
