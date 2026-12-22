import QtQuick
import QtQuick.Templates as T
import Portal

// One choice in the theme picker: a miniature of the app in that look, and its name.
T.AbstractButton {
    id: tile

    // dark, light, system
    property string look: "dark"
    property bool selected: false
    property string detail: ""

    implicitWidth: 200
    implicitHeight: frame.height + 32
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScaleLarge : 1

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.description: detail
    Accessible.checked: selected

    // Space works on its own; Enter should too.
    Keys.onReturnPressed: tile.click()
    Keys.onEnterPressed: tile.click()

    background: Item {}

    contentItem: Item {
        Rectangle {
            id: frame
            width: parent.width
            height: Math.round(width * 0.62)
            radius: Theme.radius + 2
            color: "transparent"
            border.width: tile.selected ? 2 : 1
            border.color: tile.selected ? Theme.accent : tile.hovered ? Theme.lineStrong : Theme.line

            Behavior on border.color {
                ColorAnimation { duration: Theme.fast }
            }

            // The drawing sits inside the border, clipped to the rounded frame.
            Item {
                id: picture
                anchors.fill: parent
                anchors.margins: 4
                clip: true

                SettingsMiniApp {
                    width: parent.width
                    height: parent.height
                    look: tile.look === "light" ? "light" : "dark"
                    corner: Theme.radius - 2
                }
                // Match system: the right half shows the other look.
                Item {
                    visible: tile.look === "system"
                    x: Math.round(parent.width / 2)
                    width: parent.width - x
                    height: parent.height
                    clip: true

                    SettingsMiniApp {
                        x: -parent.x
                        width: picture.width
                        height: picture.height
                        look: "light"
                        corner: Theme.radius - 2
                    }
                }
            }

            FocusRing {
                visible: tile.visualFocus
                ringRadius: frame.radius
            }
        }

        Label {
            id: name
            x: 2
            y: frame.height + 11
            text: tile.text
            role: "strong"
            font.weight: tile.selected ? Font.DemiBold : Font.Medium
            color: tile.selected || tile.hovered ? Theme.text : Theme.textMuted
        }
        Label {
            // The one in use says so, for those who do not see the colour of its frame.
            readonly property string said: tile.detail.length > 0 ? tile.detail : tile.selected ? qsTr("In use") : ""
            visible: said.length > 0
            anchors.left: name.right
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.baseline: name.baseline
            text: said
            role: "small"
            color: tile.selected ? Theme.accentText : Theme.textDim
        }
    }
}
