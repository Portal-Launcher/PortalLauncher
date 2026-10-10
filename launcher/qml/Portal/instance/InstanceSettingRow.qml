import QtQuick
import Portal

// One setting of an instance: what it is on the left, its control on the
// right. With `stacked` the control gets the full width underneath instead.
//
// Give it a `key` (or several `keys`) from the instance's settings and it
// knows the rest by itself: whether the row is an advanced one, whether the
// instance follows the launcher's default or has its own value, and how to go
// back. A row on the default says "Default: 6 GB" after its name. A row set
// for this instance carries the accent bar and a button that returns it to
// the default. With a `kind` it also builds the usual control for the value;
// anything else goes in as children.
FocusScope {
    id: row

    property string title
    property string detail
    property bool stacked: false
    property bool dimmed: false
    // false takes the row out, for what this launcher or this game version cannot do
    property bool present: true

    // The settings key the row stands for, or several when it shows more than one value.
    property string key: ""
    property var keys: key.length > 0 ? [key] : []
    // toggle, text, number or choice builds the control; empty leaves it to the children.
    property string kind: ""
    // For text: a wider field, a monospaced one, what an empty field says.
    property real fieldWidth: 250
    property bool mono: false
    property string placeholder: qsTr("None")
    // For number.
    property int from: 0
    property int to: 999999
    property string unit: ""
    // For choice: [{ value, label }]
    property var options: []
    // The switch a click anywhere on the row flips.
    property Item toggle: null

    // The tab this row is on: it holds the settings and offers the undo.
    readonly property var page: {
        let p = parent
        while (p && p.isInstanceSettingsTab !== true)
            p = p.parent
        return p
    }
    readonly property var prefs: page ? page.prefs : null
    readonly property var value: prefs !== null && key.length > 0 ? prefs.values[key] : undefined

    property bool advanced: prefs !== null && key.length > 0 && prefs.levels[key] === "advanced"
    // Whether the launcher has a default behind this row at all.
    property bool inherits: prefs !== null && keys.some(k => prefs.inherited[k] !== undefined)
    // Set for this instance, as opposed to following the default.
    property bool own: prefs !== null && keys.some(k => prefs.own[k] === true)
    // The default in a few words, for the line after the name and the tip of the way back.
    property string defaultText: {
        if (prefs === null || key.length === 0 || prefs.inherited[key] === undefined)
            return ""
        const base = prefs.inherited[key]
        if (kind === "toggle")
            return base ? qsTr("on") : qsTr("off")
        if (kind === "number")
            return unit.length > 0 ? base + " " + unit : String(base)
        if (kind === "choice") {
            const hit = options.find(o => o.value === base)
            return hit ? hit.label : String(base)
        }
        return String(base).length > 0 ? String(base) : qsTr("none")
    }

    default property alias control: slot.data
    readonly property real slotWidth: width - 32
    readonly property bool isInstanceSettingRow: true
    readonly property bool shown: present && (!advanced || SettingsUi.advanced)
    readonly property bool first: parent !== null && parent.firstShown === row
    readonly property bool keyboardInside: activeFocus && Window.activeFocusItem !== null && Window.activeFocusItem.visualFocus === true
    readonly property real fullHeight: stacked ? words.height + side.height + 38 : Math.max(56, words.height + 26, side.height + 24)
    // 0 to 1: how far the row has arrived. Only the Advanced settings switch animates it.
    property real reveal: shown ? 1 : 0

    // Emitted when the way back to the default is pressed. Rows with a key handle it themselves.
    signal resetRequested()

    function set(next) {
        if (prefs !== null && key.length > 0)
            prefs.set(key, next)
    }

    function backToDefault() {
        if (prefs === null || keys.length === 0) {
            resetRequested()
            return
        }
        const target = prefs
        const names = keys
        const before = names.map(k => target.values[k])
        target.resetOwn(names)
        resetRequested()
        if (page && page.offerUndo)
            page.offerUndo(qsTr("%1 follows the default again").arg(title), () => {
                for (let i = 0; i < names.length; i++) {
                    if (before[i] !== undefined)
                        target.set(names[i], before[i])
                }
            })
    }

    width: parent ? parent.width : 0
    implicitHeight: Math.round(fullHeight * reveal)
    visible: reveal > 0
    opacity: reveal
    clip: reveal < 1

    Behavior on reveal {
        enabled: row.advanced && SettingsUi.revealing
        NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: title
    Accessible.description: sourceLine.text.length > 0 ? detail + " " + sourceLine.text + "." : detail

    HoverHandler {
        id: hover
        cursorShape: row.toggle !== null && row.toggle.enabled && !row.dimmed ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    TapHandler {
        enabled: row.toggle !== null && row.toggle.enabled && !row.dimmed
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: {
            row.toggle.toggle()
            row.toggle.toggled()
        }
    }

    Rectangle {
        visible: !row.first
        x: 16
        width: parent.width - 32
        height: 1
        color: Theme.line
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radius
        color: Theme.raised
        opacity: hover.hovered || row.keyboardInside ? 1 : 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.instant }
        }
    }

    // Marks a value that is this instance's own.
    Rectangle {
        visible: row.own
        y: 12
        width: 3
        height: parent.height - 24
        radius: 1.5
        color: Theme.accent
    }

    Column {
        id: words
        x: 16
        y: row.stacked ? 14 : Math.round((row.fullHeight - height) / 2)
        width: row.stacked ? row.width - 32 - (backSlot.visible ? 36 : 0) : row.width - 32 - side.width - 24
        spacing: 3
        opacity: row.dimmed ? 0.45 : 1

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Item {
            width: parent.width
            height: Math.max(titleText.height, 16)

            Label {
                id: titleText
                width: Math.min(implicitWidth, parent.width)
                anchors.verticalCenter: parent.verticalCenter
                text: row.title
                role: "strong"
            }
            Loader {
                id: mark
                x: titleText.width + 7
                anchors.verticalCenter: parent.verticalCenter
                active: row.advanced
                visible: active
                source: active ? "../settings/SettingsAdvancedMark.qml" : ""
            }
            // Where the value comes from, in the same words on every row.
            Label {
                id: sourceLine
                x: titleText.width + (mark.active ? 21 : 0) + 12
                width: Math.max(0, parent.width - x)
                anchors.verticalCenter: parent.verticalCenter
                visible: row.inherits && text.length > 0 && width > 60
                text: row.own ? qsTr("Set for this instance") : row.defaultText.length > 0 ? qsTr("Default: %1").arg(row.defaultText) : qsTr("Default")
                role: "small"
                color: row.own ? Theme.accentText : Theme.textDim
                elide: Text.ElideMiddle
            }
        }
        Label {
            visible: row.detail.length > 0
            width: parent.width
            text: row.detail
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    // The way back to the default for a stacked row sits beside its name.
    Loader {
        id: backSlot
        x: row.width - 16 - width
        y: 10
        active: row.own && row.stacked
        visible: active
        sourceComponent: backButton
    }

    Component {
        id: backButton

        IconButton {
            objectName: row.key.length > 0 ? "back-" + row.key : ""
            extent: 28
            iconName: "rotate-ccw"
            iconSize: 14
            tip: row.defaultText.length > 0 ? qsTr("Back to the default: %1").arg(row.defaultText) : qsTr("Back to the default")
            onClicked: row.backToDefault()
        }
    }

    Row {
        id: side
        x: row.stacked ? 16 : row.width - 16 - width
        y: row.stacked ? words.y + words.height + 12 : Math.round((row.fullHeight - height) / 2)
        spacing: 6
        layoutDirection: row.stacked ? Qt.LeftToRight : Qt.RightToLeft
        enabled: !row.dimmed
        opacity: row.dimmed ? 0.45 : 1

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Row {
            id: slot
            spacing: 8
            anchors.verticalCenter: parent.verticalCenter
        }
        Loader {
            active: row.kind.length > 0
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: row.kind === "toggle" ? toggleKind : row.kind === "number" ? numberKind : row.kind === "choice" ? choiceKind : row.kind === "text" ? textKind : null
        }
        // After the control in tab order, before it on screen.
        Loader {
            active: row.own && !row.stacked
            visible: active
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: backButton
        }
    }

    Component {
        id: toggleKind

        Switch {
            id: toggleSwitch
            objectName: "set-" + row.key
            quiet: true
            checked: row.value === true
            Accessible.name: row.title
            Accessible.description: row.detail
            Component.onCompleted: row.toggle = toggleSwitch
            onToggled: {
                row.set(checked)
                checked = Qt.binding(() => row.value === true)
            }
        }
    }

    Component {
        id: textKind

        TextField {
            objectName: "set-" + row.key
            width: row.stacked ? row.slotWidth : Math.min(row.fieldWidth, row.width * 0.5)
            font.family: row.mono ? Theme.fontMono : Theme.fontUi
            font.pixelSize: row.mono ? 12 : 13
            text: row.value !== undefined ? String(row.value) : ""
            placeholderText: row.placeholder
            Accessible.name: row.title
            Accessible.description: row.detail
            onEditingFinished: {
                row.set(text)
                text = Qt.binding(() => row.value !== undefined ? String(row.value) : "")
            }
        }
    }

    Component {
        id: numberKind

        Row {
            spacing: 8

            TextField {
                id: numberField
                objectName: "set-" + row.key
                width: 64 + (row.unit.length > 0 ? numberUnit.width + 8 : 0)
                rightPadding: row.unit.length > 0 ? numberUnit.width + 19 : 11
                horizontalAlignment: row.unit.length > 0 ? TextInput.AlignRight : TextInput.AlignHCenter
                text: row.value !== undefined ? row.value : ""
                validator: IntValidator { bottom: row.from; top: row.to }
                invalid: !acceptableInput
                Accessible.name: row.title
                Accessible.description: qsTr("%1 to %2").arg(row.from).arg(row.to)
                onEditingFinished: {
                    if (acceptableInput)
                        row.set(parseInt(text))
                    text = Qt.binding(() => row.value !== undefined ? row.value : "")
                }

                Label {
                    id: numberUnit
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
                    shown: numberField.invalid && (numberField.hovered || numberField.activeFocus)
                }
            }
        }
    }

    Component {
        id: choiceKind

        Segmented {
            objectName: "set-" + row.key
            options: row.options
            value: row.value
            onPicked: v => {
                row.set(v)
                value = Qt.binding(() => row.value)
            }
        }
    }
}
