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
    implicitHeight: frame.height + 34
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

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

            transform: Translate {
                y: tile.down ? 0 : tile.hovered && !tile.selected ? -2 : 0
                Behavior on y {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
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
                    }
                }
            }

            FocusRing {
                visible: tile.visualFocus
                ringRadius: frame.radius
            }
        }

        Rectangle {
            id: dot
            x: 2
            y: frame.height + 12
            width: 16
            height: 16
            radius: 8
            color: tile.selected ? Theme.accent : "transparent"
            border.width: tile.selected ? 0 : 1
            border.color: Theme.lineStrong

            Rectangle {
                visible: tile.selected
                anchors.centerIn: parent
                width: 6
                height: 6
                radius: 3
                color: Theme.accentInk
            }
        }
        Label {
            id: name
            anchors.left: dot.right
            anchors.leftMargin: 8
            anchors.verticalCenter: dot.verticalCenter
            text: tile.text
            role: "strong"
            font.weight: tile.selected ? Font.DemiBold : Font.Medium
            color: tile.selected || tile.hovered ? Theme.text : Theme.textMuted
        }
        Label {
            visible: tile.detail.length > 0
            anchors.left: name.right
            anchors.leftMargin: 8
            anchors.right: parent.right
            anchors.baseline: name.baseline
            text: tile.detail
            role: "small"
            color: Theme.textDim
        }
    }
}
