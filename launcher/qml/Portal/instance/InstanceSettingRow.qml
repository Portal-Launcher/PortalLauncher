import QtQuick
import Portal

// One setting of an instance, built like a row in Settings: what it is on the
// left, its control on the right. With `stacked` the control gets the full
// width underneath instead.
//
// Give it a `key` (or several `keys`) from the instance's settings and it
// knows the rest by itself: whether the row is an advanced one, whether the
// instance follows Settings or has its own value, and how to go back. The
// words after its name say which, in the same place on every row: "From
// Settings, 6 GB", or "Own value, Settings has 6 GB" in the accent with the
// way back beside the control. A change says so on the row for a few
// seconds, with an Undo. With a `kind` it also builds the usual control for
// the value; anything else goes in as children.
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
    // Keys of the Settings page that land on this row, from its list of instances
    // that set their own value, when they are not the row's own keys.
    property var landsFor: []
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
    // The values as words, for "was 6 GB", where the usual reading is not enough.
    property var describe: null
    // Where a value that is not one of Portal's settings is kept, said in the place of "From
    // Settings": "In game options" for one written into the game's own options file.
    property string keptIn: ""

    // The tab this row is on: it holds the settings.
    readonly property var page: {
        let p = parent
        while (p && p.isInstanceSettingsTab !== true)
            p = p.parent
        return p
    }
    readonly property var prefs: page ? page.prefs : null
    readonly property var value: prefs !== null && key.length > 0 ? prefs.values[key] : undefined

    property bool advanced: prefs !== null && key.length > 0 && prefs.levels[key] === "advanced"
    // Whether Settings has a value behind this row at all.
    property bool inherits: prefs !== null && keys.some(k => prefs.inherited[k] !== undefined)
    // Set for this instance, as opposed to following Settings.
    property bool own: prefs !== null && keys.some(k => prefs.own[k] === true)
    // The value in Settings in a few words, for the line after the name and the tip of the way back.
    property string defaultText: {
        if (prefs === null || key.length === 0 || prefs.inherited[key] === undefined)
            return ""
        return valueWords([prefs.inherited[key]])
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

    // Emitted when the way back to Settings is pressed. Rows with a key handle it themselves.
    signal resetRequested()

    function set(next) {
        if (prefs !== null && key.length > 0)
            prefs.set(key, next)
    }

    function valueWords(values) {
        if (describe)
            return describe(values)
        if (values.length > 1)
            return values.join(" x ")
        const v = values[0]
        if (typeof v === "boolean" || kind === "toggle")
            return v === true ? qsTr("on") : qsTr("off")
        if (kind === "choice") {
            const hit = options.find(o => o.value === v)
            if (hit)
                return hit.label
        }
        if (kind === "number" && unit.length > 0)
            return v + " " + unit
        const text = String(v ?? "")
        return text.length === 0 ? qsTr("none") : text.length > 28 ? text.slice(0, 27) + "…" : text
    }

    // Says the change on the row, and remembers what was there for the Undo.
    readonly property bool watched: prefs !== null && keys.length > 0
    readonly property string valueKey: watched ? keys.map(k => String(prefs.values[k])).join("\u0001") + "\u0001" + own : String(own)
    property var lastValues: null
    property bool lastOwn: false
    property bool settling: false
    property double touchedAt: 0
    readonly property bool engaged: hover.hovered || activeFocus

    onEngagedChanged: touchedAt = Date.now()

    function putBack(values) {
        const target = prefs
        const names = keys
        settling = true
        for (let i = 0; i < names.length; i++) {
            if (values[i] !== undefined)
                target.set(names[i], values[i])
        }
        settling = false
        lastValues = names.map(k => target.values[k])
        lastOwn = own
    }

    onValueKeyChanged: {
        const before = lastValues
        const wasOwn = lastOwn
        lastValues = watched ? keys.map(k => prefs.values[k]) : null
        lastOwn = own
        if (settling || !(engaged || Date.now() - touchedAt < 4000))
            return
        const undo = watched && before !== null ? () => row.putBack(before) : null
        if (own && !wasOwn)
            status.tell(watched && before !== null ? qsTr("Set for this instance, was %1").arg(valueWords(before)) : qsTr("Set for this instance"), undo)
        else if (!own && wasOwn)
            status.tell(qsTr("Follows Settings again"), undo)
        else if (watched && before !== null)
            status.tell(qsTr("Saved, was %1").arg(valueWords(before)), undo)
    }
    Component.onCompleted: {
        lastValues = watched ? keys.map(k => prefs.values[k]) : null
        lastOwn = own
    }

    function backToDefault() {
        if (prefs !== null && keys.length > 0)
            prefs.resetOwn(keys)
        resetRequested()
    }

    // A short wash of the accent, so the eye finds the row the page just landed on.
    function flash() {
        if (!Theme.reduceMotion)
            glow.restart()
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
    Accessible.description: status.text.length > 0 ? detail + " " + status.text + "." : detail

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

    Rectangle {
        id: glowFill
        anchors.fill: parent
        anchors.margins: 4
        radius: Theme.radius
        color: Theme.accent
        opacity: 0
        visible: opacity > 0

        SequentialAnimation {
            id: glow
            NumberAnimation { target: glowFill; property: "opacity"; from: 0; to: Theme.dark ? 0.2 : 0.16; duration: Theme.fast }
            PauseAnimation { duration: Theme.markHold }
            NumberAnimation { target: glowFill; property: "opacity"; to: 0; duration: Theme.markFade; easing.type: Easing.OutCubic }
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
        width: row.stacked ? row.width - 32 - (row.inherits ? 36 : 0) : row.width - 32 - side.width - 24
        spacing: 3
        opacity: row.dimmed ? 0.45 : 1

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Item {
            width: parent.width
            height: Math.max(titleText.height, 18)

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
            SettingsRowStatus {
                id: status
                x: titleText.width + (mark.active ? 28 : 12)
                width: Math.max(0, parent.width - x)
                anchors.verticalCenter: parent.verticalCenter
                strong: row.own
                text: row.keptIn.length > 0 ? row.keptIn
                    : !row.inherits ? ""
                    : row.own ? (row.defaultText.length > 0 ? qsTr("Own value, Settings has %1").arg(row.defaultText) : qsTr("Own value"))
                    : row.defaultText.length > 0 ? qsTr("From Settings, %1").arg(row.defaultText) : qsTr("From Settings")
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

    // The way back to Settings for a stacked row sits beside its name.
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
            tip: row.defaultText.length > 0 ? qsTr("Follow Settings again: %1").arg(row.defaultText) : qsTr("Follow Settings again")
            Accessible.name: qsTr("Follow Settings again for %1").arg(row.title)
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
        // After the control in tab order, before it on screen. Its place is kept while the
        // row follows Settings, so the words beside it never rewrap when it comes.
        Item {
            visible: row.inherits && !row.stacked
            width: 28
            height: 28
            anchors.verticalCenter: parent.verticalCenter

            Loader {
                active: row.own && !row.stacked
                sourceComponent: backButton
            }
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
                if (text !== (row.value !== undefined ? String(row.value) : ""))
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
                    if (acceptableInput) {
                        // Read the way the validator reads it, so "1,024" is 1024 and not 1.
                        const n = Number.fromLocaleString(Qt.locale(validator.locale), text)
                        if (n !== row.value)
                            row.set(n)
                    }
                    text = Qt.binding(() => row.value !== undefined ? row.value : "")
                }
                // Text that is no such number never counts as finished: the old one comes back.
                onActiveFocusChanged: {
                    if (!activeFocus && !acceptableInput)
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
