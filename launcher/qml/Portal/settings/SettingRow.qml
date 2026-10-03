import QtQuick
import Portal
import "SettingsText.js" as SettingsText

// One setting: its name, a line on what it does, and the control on the right.
// Anything too wide for the right side goes in `below`. Give it `store` and
// `settingKey` and it knows when the value differs from the default.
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
    default property alias control: slot.data
    property alias badges: badgeSlot.data
    property alias lead: leadSlot.data
    property alias notes: noteSlot.data
    property alias below: belowSlot.data

    readonly property bool isSettingRow: true
    readonly property bool matches: !SettingsUi.searching || SettingsText.matches(label + " " + description + " " + keywords, SettingsUi.words)
    readonly property bool changed: {
        if (!store || !store.changedKeys)
            return false
        for (const key of settingKeys) {
            if (store.changedKeys.indexOf(key) >= 0)
                return true
        }
        return false
    }
    readonly property bool shown: present && matches && (!SettingsUi.changedOnly || changed)
    readonly property int textInset: iconName.length > 0 ? 34 : leadSlot.children.length > 0 ? leadSlot.width + 14 : 0
    readonly property bool first: parent !== null && parent.firstShown === row
    readonly property bool stacked: slot.width > 0 && width - 32 - side.width - 16 < textMinimum
    readonly property bool keyboardInside: activeFocus && Window.activeFocusItem !== null && Window.activeFocusItem.visualFocus === true
    readonly property string markColor: String(Theme.mix(Theme.surface, Theme.accent, Theme.dark ? 0.42 : 0.3))

    signal resetDone()

    function resetToDefault() {
        const before = settingKeys.map(key => store[key])
        const keys = settingKeys
        const target = store
        for (const key of keys)
            target.reset(key)
        resetDone()
        SettingsUi.offerUndo(qsTr("%1 is back to its default").arg(label), () => {
            for (let i = 0; i < keys.length; i++)
                target[keys[i]] = before[i]
        })
    }

    width: parent ? parent.width : 0
    implicitHeight: shown ? Math.max(minimumHeight, (belowSlot.children.length > 0 ? belowSlot.y + belowSlot.height : head.y + head.height) + 13) : 0
    visible: shown

    Accessible.role: Accessible.Grouping
    Accessible.name: label
    Accessible.description: description

    HoverHandler {
        id: hover
        cursorShape: row.toggle !== null && row.toggle.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    TapHandler {
        enabled: row.toggle !== null && row.toggle.enabled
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

    // Marks a value that is not the default.
    Rectangle {
        visible: row.changed
        y: 12
        width: 3
        height: parent.height - 24
        radius: 1.5
        color: Theme.accent
    }

    Item {
        id: head
        x: 16
        y: 13
        width: parent.width - 32
        height: row.stacked ? Math.max(textColumn.height, leadSlot.height) + 10 + side.height : Math.max(textColumn.height, side.height, leadSlot.height)

        Icon {
            visible: row.iconName.length > 0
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
            width: (row.stacked || slot.width === 0 ? parent.width : parent.width - side.width - 20) - row.textInset
            anchors.verticalCenter: row.stacked ? undefined : parent.verticalCenter
            spacing: 3
            opacity: row.dim ? 0.5 : 1

            Item {
                width: parent.width
                height: Math.max(labelText.height, badgeSlot.height)

                Label {
                    id: labelText
                    width: Math.min(implicitWidth, parent.width - (badgeSlot.children.length > 0 ? badgeSlot.width + 8 : 0))
                    anchors.verticalCenter: parent.verticalCenter
                    text: SettingsUi.searching ? SettingsText.mark(row.label, SettingsUi.words, row.markColor, String(Theme.text)) : row.label
                    textFormat: SettingsUi.searching ? Text.RichText : Text.PlainText
                    role: "strong"
                    wrapMode: row.labelWrap ? Text.WordWrap : Text.NoWrap
                    elide: row.labelWrap ? Text.ElideNone : Text.ElideMiddle
                }
                Row {
                    id: badgeSlot
                    x: labelText.width + 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                }
            }
            Label {
                visible: row.description.length > 0
                width: parent.width
                text: SettingsUi.searching ? SettingsText.mark(row.description, SettingsUi.words, row.markColor, String(Theme.text)) : row.description
                textFormat: SettingsUi.searching ? Text.RichText : Text.PlainText
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Column {
                id: noteSlot
                width: parent.width
                topPadding: children.length > 0 ? 3 : 0
                spacing: 6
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
                spacing: 8
                enabled: !row.dim
                opacity: row.dim ? 0.5 : 1
                anchors.verticalCenter: parent.verticalCenter
            }
            // After the control in tab order, before it on screen.
            Loader {
                id: resetLoader
                active: row.changed
                visible: active
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: IconButton {
                    extent: 28
                    iconName: "rotate-ccw"
                    iconSize: 14
                    tip: row.defaultText.length > 0 ? qsTr("Reset to default: %1").arg(row.defaultText) : qsTr("Reset to default")
                    onClicked: row.resetToDefault()
                }
            }
        }
    }

    Column {
        id: belowSlot
        x: 16 + row.textInset
        y: head.y + head.height + 12
        width: parent.width - 32 - row.textInset
        spacing: 10
        enabled: !row.dim
        opacity: row.dim ? 0.5 : 1
    }
}
