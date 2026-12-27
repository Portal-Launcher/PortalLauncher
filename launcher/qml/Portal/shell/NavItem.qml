import QtQuick
import QtQuick.Templates as T
import Portal

// One destination in the sidebar.
T.AbstractButton {
    id: item

    property string iconName
    property bool current: false
    // It shows by itself that it is open. The others have the marker that slides behind them.
    property bool marked: false
    property bool compact: false
    property string badge: ""
    property color badgeTone: Theme.textDim
    property string shortcut: ""

    implicitHeight: 38
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    // Qt presses a button on Space alone.
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }

    Accessible.role: Accessible.PageTab
    Accessible.name: text
    Accessible.selected: current

    background: Rectangle {
        radius: Theme.radius
        // A step towards the marker's own colour in both looks. On the light sidebar the
        // raised tone is brighter than the marker, and a hovered row outshone the open one.
        color: item.current ? (item.marked ? Theme.alpha(Theme.accent, Theme.dark ? 0.2 : 0.18) : "transparent") : item.down ? Theme.hover : item.hovered ? (Theme.dark ? Theme.raised : Theme.mix(Theme.sunken, Theme.hover, 0.55)) : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Rectangle {
            visible: item.marked && item.current
            x: -10
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 18
            radius: 1.5
            color: Theme.accent
        }
        FocusRing {
            visible: item.visualFocus
        }
    }

    contentItem: Item {
        Icon {
            id: glyph
            x: item.compact ? Math.round((parent.width - width) / 2) : 12
            anchors.verticalCenter: parent.verticalCenter
            name: item.iconName
            size: 18
            color: item.current ? Theme.accentText : item.hovered ? Theme.text : Theme.textMuted

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
        }
        Label {
            visible: !item.compact
            x: 42
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (badgeLabel.visible ? badgeLabel.width + 20 : 10)
            text: item.text
            role: "strong"
            font.weight: item.current ? Font.DemiBold : Font.Medium
            color: item.current || item.hovered ? Theme.text : Theme.textMuted
        }
        Label {
            id: badgeLabel
            visible: !item.compact && item.badge.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: item.badge
            role: "small"
            tabular: true
            // On the marker the quiet tone is too faint.
            color: item.current ? Theme.textMuted : item.badgeTone
        }
    }

    Tip {
        text: !item.compact ? "" : item.badge.length > 0 ? item.text + "  " + item.badge : item.text
        shortcut: item.shortcut
        shown: item.hovered && item.compact
        side: "right"
    }
}
