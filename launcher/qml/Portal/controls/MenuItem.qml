import QtQuick
import QtQuick.Templates as T
import Portal

T.MenuItem {
    id: item

    property string iconName: ""
    property string shortcut: ""
    property bool destructive: false

    readonly property color ink: !enabled ? Theme.textDisabled : destructive ? Theme.danger : Theme.text

    implicitHeight: 32
    // A hidden item takes no room in the list.
    height: visible ? implicitHeight : 0
    implicitWidth: row.implicitWidth + shortcutLabel.implicitWidth + 44
    leftPadding: 10
    rightPadding: 10
    hoverEnabled: true

    Accessible.role: Accessible.MenuItem
    Accessible.name: text

    contentItem: Item {
        Row {
            id: row
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Icon {
                width: 16
                name: item.checkable ? (item.checked ? "check" : "") : item.iconName
                size: 15
                color: item.destructive && item.enabled ? Theme.danger : item.highlighted ? Theme.text : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: item.text
                color: item.ink
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Label {
            id: shortcutLabel
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            // Key names as SettingsKeys lists them, translated one by one ("Ctrl+V", "Ctrl G").
            text: item.shortcut.split(/([ +])/).map(part => qsTranslate("KeyNames", part)).join("")
            role: "meta"
            color: Theme.textDim
        }
        Icon {
            visible: item.subMenu !== null
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            name: "chevron-right"
            size: 14
            color: Theme.textDim
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: !item.enabled ? "transparent" : item.down ? Theme.pressed : item.highlighted ? (item.destructive ? Theme.alpha(Theme.danger, 0.14) : Theme.hover) : "transparent"
    }
}
