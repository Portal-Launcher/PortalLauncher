import QtQuick
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

// One setting: its name, a line on what it does, and the control on the right.
// Anything too wide for the right side goes in `below`. Give it `store` and
// `settingKey` and it knows when the value differs from the default, and
// whether it is an advanced setting.
//
// An advanced row is not on the page while Advanced settings is off. A search
// or the Changed filter still finds it: it then shows with its mark and one
// button that switches Advanced settings on and goes to the row in its place.
FocusScope {
    id: row

    property string label
    property string description
    property string keywords: ""
    property var store: null
    property string settingKey: ""
    property var settingKeys: settingKey.length > 0 ? [settingKey] : []
    property string defaultText: ""
    property bool dim: false
    property Item toggle: null
    property int textMinimum: 240
    property bool labelWrap: true
    property string iconName: ""
    property int minimumHeight: 56
    // false takes the row out entirely, whatever the search says
    property bool present: true
    // The list of instances that set their own value shows under the words; a row
    // that shows it somewhere else of its own turns this off.
    property bool showOverrides: true
    // What the backend found wrong with the value (a folder on a drive that is gone, a
    // program that was deleted) is said under the words. A row that stands for another
    // key's value names it here.
    property string problemKey: settingKey
    readonly property string problemText: problemKey.length > 0 ? String(SettingsUi.problems[problemKey] ?? "") : ""
    // What was wrong with the last thing typed into the row, which was not kept.
    property string refusedText: ""
    // Changed since Portal started, and only counts from its next start.
    readonly property bool waitsForRestart: settingKeys.some(key => SettingsUi.restartKeys.indexOf(key) >= 0)
    // The store says which of its keys are advanced; a row built by hand says so itself.
    property bool advanced: store !== null && store.levels !== undefined && settingKey.length > 0 && store.levels[settingKey] === "advanced"
    default property alias control: slot.data
    property alias badges: badgeSlot.data
    property alias lead: leadSlot.data
    property alias notes: noteSlot.data
    property alias below: belowSlot.data

    readonly property bool isSettingRow: true
    // The name of the group the row sits in, which it answers to as well.
    readonly property string groupTitle: {
        for (let p = parent; p; p = p.parent) {
            if (p.isSettingsGroup)
                return p.title
        }
        return ""
    }
    // The questions this row is the answer to, in a person's words ("where are my instances").
    // A search ranks a row found by these above one that only has the word in its name.
    property string answers: ""
    // What the row goes by in a search and the command palette when its label carries a number
    // ("Portal uses 3.2 GB"): the label without the number is no name ("Portal uses").
    property string searchName: ""
    // How well the row answers the search (Settings.searchScore); the page puts rows in this order.
    readonly property real score: SettingsUi.scoreOf(answers, searchName.length > 0 ? label + " " + searchName : label, keywords + (advanced ? " advanced" : ""), groupTitle, description)
    readonly property bool matches: !SettingsUi.searching || (score > 0 && score >= SettingsUi.floor)
    readonly property bool changed: {
        if (!store || !store.changedKeys)
            return false
        for (const key of settingKeys) {
            if (store.changedKeys.indexOf(key) >= 0)
                return true
        }
        return false
    }
    // Found by a filter while Advanced settings is off: shown, but not editable where it stands.
    readonly property bool locked: advanced && !SettingsUi.advanced
    readonly property bool shown: present && matches && (!SettingsUi.changedOnly || changed) && (!advanced || SettingsUi.advanced || SettingsUi.filtering)
    // How wide what stands before the words is. A group with faces in it gives its icons the same room, so that all of
    // its words begin on one line.
    property int leadWidth: 20
    readonly property int textInset: iconName.length > 0 ? leadWidth + 14 : leadSlot.children.length > 0 ? leadSlot.width + 14 : 0
    readonly property bool first: parent !== null && parent.firstShown === row
    // From the control and the kept place of the reset button, not from the row they sit in, which
    // lays itself out again when this flips.
    readonly property bool stacked: !locked && slot.width > 0 && width - 32 - slot.width - (watched ? 34 : 0) - 16 < textMinimum
    readonly property bool keyboardInside: activeFocus && Window.activeFocusItem !== null && Window.activeFocusItem.visualFocus === true
    readonly property string markColor: String(Theme.mix(Theme.surface, Theme.accent, Theme.dark ? 0.42 : 0.3))
    readonly property real fullHeight: Math.max(minimumHeight, (belowSlot.visible && belowSlot.height > 0 ? belowSlot.y + belowSlot.height : head.y + head.height) + 13)
    // 0 to 1: how far the row has arrived. Only the Advanced settings switch animates it.
    property real reveal: shown ? 1 : 0

    signal resetDone()

    // The value as words, for "was 4 GB". A row whose values need more than the
    // usual reading (a size in MB, two numbers) gives its own.
    property var describe: null
    readonly property bool watched: store !== null && settingKeys.length > 0
    readonly property string valueKey: watched ? settingKeys.map(key => String(store[key])).join("\u0001") : ""
    property var lastValues: null
    // Set while the row puts values back itself, so that is not told as a change.
    property bool settling: false
    // A change counts as the person's own while the pointer or the keyboard is on
    // the row, or was a moment ago (a list that opened over the page).
    property double touchedAt: 0
    readonly property bool engaged: hover.hovered || activeFocus

    onEngagedChanged: touchedAt = Date.now()

    function valueWords(values) {
        if (describe)
            return describe(values)
        const v = values[0]
        if (values.length > 1)
            return values.join(" x ")
        if (typeof v === "boolean")
            return v ? qsTr("on") : qsTr("off")
        // Choice and number rows carry these; a plain row does not.
        const options = row["options"]
        if (Array.isArray(options)) {
            const hit = options.find(o => o.value === v)
            if (hit)
                return hit.label
        }
        const unit = row["unit"]
        if (unit !== undefined && String(unit).length > 0)
            return v + " " + unit
        const text = String(v ?? "")
        return text.length === 0 ? qsTr("empty") : text.length > 28 ? text.slice(0, 27) + "\u2026" : text
    }

    function putBack(values) {
        const keys = settingKeys
        const target = store
        settling = true
        for (let i = 0; i < keys.length; i++)
            target[keys[i]] = values[i]
        settling = false
        lastValues = keys.map(key => target[key])
    }

    onValueKeyChanged: {
        if (!watched)
            return
        const now = settingKeys.map(key => store[key])
        const before = lastValues
        lastValues = now
        if (settling || before === null || !(engaged || Date.now() - touchedAt < 4000))
            return
        status.tell(changed ? qsTr("Saved, was %1").arg(valueWords(before)) : qsTr("Back to the default"), () => row.putBack(before))
    }
    Component.onCompleted: {
        if (watched)
            lastValues = settingKeys.map(key => store[key])
    }

    // The Undo for it shows on the row itself.
    function resetToDefault() {
        for (const key of settingKeys)
            store.reset(key)
        refusedText = ""
        resetDone()
    }

    // A short glow, so the eye finds the row the page just jumped to.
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
    Accessible.name: label
    Accessible.description: description

    // The row itself as one search result, for the keyboard: Up and Down walk the results
    // in the order they are shown, Enter goes into the row, Escape back to the search.
    function takeResultFocus() {
        resultKeys.forceActiveFocus(Qt.OtherFocusReason)
    }
    function enterRow() {
        if (locked) {
            SettingsUi.showRow(row)
            return
        }
        const next = resultKeys.nextItemInFocusChain(true)
        for (let p = next; p; p = p.parent) {
            if (p === row) {
                next.forceActiveFocus(Qt.TabFocusReason)
                return
            }
        }
    }
    Item {
        id: resultKeys
        // Tells the page to keep it in view, like a control with a focus ring.
        readonly property bool visualFocus: activeFocus
        x: 4
        y: 4
        width: row.width - 8
        height: row.height - 8
        Accessible.role: Accessible.ListItem
        Accessible.name: row.label
        Accessible.description: row.description
        Keys.onUpPressed: SettingsUi.stepResult(row, -1)
        Keys.onDownPressed: SettingsUi.stepResult(row, 1)
        Keys.onReturnPressed: row.enterRow()
        Keys.onEnterPressed: row.enterRow()
        Keys.onSpacePressed: row.enterRow()
        Keys.onEscapePressed: SettingsUi.leaveResults()

        FocusRing {
            visible: resultKeys.activeFocus
        }
    }

    HoverHandler {
        id: hover
        cursorShape: row.toggle !== null && row.toggle.enabled && !row.locked ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    TapHandler {
        enabled: row.toggle !== null && row.toggle.enabled && !row.locked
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
        // One whole step of the screen, wherever the row ends: at 125% a line of 1 is one step here and two there.
        height: Math.max(1, Math.floor(Screen.devicePixelRatio)) / Math.max(1, Screen.devicePixelRatio)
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

    // Marks a value that is not the default, or one that cannot work as it stands.
    Rectangle {
        visible: row.changed || row.problemText.length > 0
        y: 12
        width: 3
        height: parent.height - 24
        radius: 1.5
        color: row.problemText.length > 0 ? Theme.danger : Theme.accent
    }

    Item {
        id: head
        x: 16
        y: 13
        width: parent.width - 32
        height: row.stacked ? Math.max(textColumn.height, leadSlot.height) + 10 + side.height : Math.max(textColumn.height, side.height, leadSlot.height)

        Icon {
            visible: row.iconName.length > 0
            x: (row.leadWidth - 20) / 2
            y: textColumn.y + 1
            name: row.iconName
            size: 18
            color: row.dim ? Theme.textDisabled : Theme.textMuted
        }

        Row {
            id: leadSlot
            anchors.verticalCenter: textColumn.verticalCenter
            opacity: row.dim ? 0.5 : 1
        }

        Column {
            id: textColumn
            x: row.textInset
            width: (row.stacked || side.width === 0 ? parent.width : parent.width - side.width - 20) - row.textInset
            anchors.verticalCenter: row.stacked ? undefined : parent.verticalCenter
            spacing: 3
            opacity: row.dim && !row.locked ? 0.5 : 1

            Item {
                width: parent.width
                height: Math.max(labelText.height, badgeSlot.height)

                Label {
                    id: labelText
                    width: Math.min(implicitWidth, parent.width - (tail.width > 0 ? tail.width + 7 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    text: SettingsUi.marking && row.shown ? SettingsText.mark(row.label, SettingsUi.markWords, row.markColor, String(Theme.text)) : row.label
                    textFormat: SettingsUi.marking && row.shown ? Text.RichText : Text.PlainText
                    role: "strong"
                    wrapMode: row.labelWrap ? Text.WordWrap : Text.NoWrap
                    elide: row.labelWrap ? Text.ElideNone : Text.ElideMiddle
                }
                Row {
                    id: tail
                    x: labelText.width + 7
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7

                    Loader {
                        active: row.advanced
                        visible: active
                        anchors.verticalCenter: parent.verticalCenter
                        source: active ? "SettingsAdvancedMark.qml" : ""
                    }
                    Row {
                        id: badgeSlot
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                    }
                }
                SettingsRowStatus {
                    id: status
                    x: labelText.width + (tail.width > 0 ? tail.width + 14 : 10)
                    width: Math.max(0, parent.width - x)
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.changed && row.defaultText.length > 0 && !row.locked ? qsTr("Default %1").arg(row.defaultText) : ""
                }
            }
            Label {
                visible: row.description.length > 0
                width: parent.width
                text: SettingsUi.marking && row.shown ? SettingsText.mark(row.description, SettingsUi.markWords, row.markColor, String(Theme.text)) : row.description
                textFormat: SettingsUi.marking && row.shown ? Text.RichText : Text.PlainText
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Column {
                id: noteSlot
                // Never hidden for having nothing in it: a note inside something hidden is not counted when it comes.
                visible: !row.locked
                width: parent.width
                height: implicitHeight > topPadding ? implicitHeight : 0
                topPadding: children.length > 0 ? 3 : 0
                spacing: 6
            }
            // What every row may have to say, whatever notes it brings itself.
            Loader {
                active: !row.locked && (row.problemText.length > 0 || row.refusedText.length > 0 || row.waitsForRestart)
                visible: active
                width: parent.width
                sourceComponent: Column {
                    topPadding: 3
                    spacing: 6

                    SettingsNote {
                        visible: row.refusedText.length > 0
                        tone: "danger"
                        text: row.refusedText
                    }
                    SettingsNote {
                        visible: row.problemText.length > 0
                        tone: "danger"
                        text: row.problemText
                    }
                    SettingsNote {
                        visible: row.waitsForRestart
                        tone: "info"
                        iconName: "rotate-cw"
                        // The restart itself is offered once, at the foot of the page.
                        text: qsTr("Takes effect the next time Portal starts.")

                    }
                }
            }
            // Which instances set their own value for this, one click from the row.
            Loader {
                active: row.showOverrides && row.settingKey.length > 0 && (row.store === Settings || row.store === SettingsUi.more)
                        && (Settings.overrides[row.settingKey] ?? []).length > 0 && !row.locked
                visible: active
                width: parent.width
                sourceComponent: SettingsOverrides {
                    settingKey: row.settingKey
                }
            }
        }

        Row {
            id: side
            x: row.stacked ? row.textInset : parent.width - width
            y: row.stacked ? textColumn.height + 10 : Math.round((parent.height - height) / 2)
            spacing: 6
            layoutDirection: row.stacked ? Qt.LeftToRight : Qt.RightToLeft

            Row {
                id: slot
                visible: !row.locked
                spacing: 8
                enabled: !row.dim
                opacity: row.dim ? 0.5 : 1
                anchors.verticalCenter: parent.verticalCenter
            }
            // After the control in tab order, before it on screen. Its place is kept while
            // the value is the default, so the words beside it never rewrap when it comes.
            Item {
                visible: row.watched && !row.locked
                width: 28
                height: 28
                anchors.verticalCenter: parent.verticalCenter

                Loader {
                    id: resetLoader
                    active: row.changed
                    sourceComponent: IconButton {
                        objectName: "reset-" + row.settingKeys.join("-")
                        extent: 28
                        iconName: "rotate-ccw"
                        iconSize: 14
                        tip: row.defaultText.length > 0 ? qsTr("Back to the default: %1").arg(row.defaultText) : qsTr("Back to the default")
                        onClicked: row.resetToDefault()
                    }
                }
            }
            // The way to a row a filter found while Advanced settings is off.
            Loader {
                active: row.locked && row.shown
                visible: active
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: Button {
                    objectName: "showInPlace-" + row.settingKeys.join("-")
                    size: "sm"
                    iconName: "wrench"
                    text: qsTr("Go to setting")
                    tip: qsTr("Turns on Advanced settings and goes to this row")
                    Accessible.name: qsTr("Turn on Advanced settings and show %1").arg(row.label)
                    onClicked: SettingsUi.showRow(row)
                }
            }
        }
    }

    Column {
        id: belowSlot
        visible: !row.locked
        x: 16 + row.textInset
        y: head.y + head.height + 12
        width: parent.width - 32 - row.textInset
        spacing: 10
        enabled: !row.dim
        opacity: row.dim ? 0.5 : 1
    }
}
