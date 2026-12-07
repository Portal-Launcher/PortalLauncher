import QtQuick
import Portal

// A setting that is a line of text: a path, a command, an address, a key.
// It is saved when the field is left or Enter is pressed. With `wide` the
// field gets the full width under the description, for values that are long.
SettingRow {
    id: row

    property string value: store !== null && settingKey.length > 0 ? String(store[settingKey] ?? "") : ""
    property real fieldWidth: 250
    property string placeholder: qsTr("None")
    property bool mono: false
    // Hides what is typed, for passwords and tokens: dots, even while it is being typed,
    // so a screen share or a screenshot never holds it.
    property bool secret: false
    property bool wide: false
    // "folder" or "program" adds a Browse button that opens the system picker.
    property string browse: ""
    property string fieldName: ""
    // Said under the description: how to read the value, or what was wrong with the last one typed.
    property string hint: ""
    property string problem: ""
    // What to say when the store will not take what was typed.
    property string refusal: qsTr("That value cannot be used here.")

    function commit(field) {
        const typed = field.text
        if (typed !== row.value && row.store !== null) {
            row.store[row.settingKey] = typed
            // The store tidies what it takes; when it took nothing, the old value is still there.
            row.problem = typed.trim().length > 0 && String(row.store[row.settingKey]) === String(field.before) && typed.trim() !== String(field.before) ? row.refusal : ""
        } else {
            row.problem = ""
        }
        field.text = Qt.binding(() => row.value)
    }

    defaultText: {
        if (store === null || store.defaults === undefined || settingKey.length === 0)
            return ""
        const def = String(store.defaults[settingKey] ?? "")
        return def.length > 0 ? def : qsTr("empty")
    }
    // "Saved, was ..." must not spell out a key or a password either.
    describe: secret ? (values => String(values[0] ?? "").length > 0 ? qsTr("one set") : qsTr("empty")) : null

    notes: [
        SettingsNote {
            visible: row.hint.length > 0 && row.problem.length === 0
            text: row.hint
        },
        SettingsNote {
            visible: row.problem.length > 0
            tone: "danger"
            text: row.problem
        }
    ]

    Component {
        id: fieldPart

        Row {
            spacing: 8

            TextField {
                id: field

                property string before: row.value

                objectName: row.fieldName
                width: (row.wide ? row.width - 32 - row.textInset : Math.min(row.fieldWidth, row.width - 32)) - (browseButton.visible ? browseButton.width + 8 : 0)
                text: row.value
                placeholderText: row.placeholder
                echoMode: row.secret ? TextInput.Password : TextInput.Normal
                font.family: row.mono ? Theme.fontMono : Theme.fontUi
                font.pixelSize: row.mono ? 12 : 13
                invalid: row.problem.length > 0
                Accessible.name: row.label
                Accessible.description: row.description
                onActiveFocusChanged: {
                    if (activeFocus)
                        before = row.value
                }
                onEditingFinished: row.commit(field)
            }
            Button {
                id: browseButton
                visible: row.browse.length > 0
                text: qsTr("Browse")
                Accessible.name: qsTr("Browse for %1").arg(row.label)
                onClicked: {
                    if (row.browse === "folder")
                        row.store.browseFolder(row.settingKey)
                    else
                        row.store.browseProgram(row.settingKey)
                }
            }
        }
    }

    Loader {
        active: !row.wide
        visible: active
        sourceComponent: fieldPart
    }

    below: Loader {
        active: row.wide
        visible: active
        width: parent.width
        sourceComponent: fieldPart
    }
}
