import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The two appearance questions a person can answer on sight: light or dark,
// and which accent. Both are the launcher's own settings, the ones the
// Settings page shows, and the window follows them the moment they change.
Column {
    id: choices

    spacing: 22

    function setMode(mode) {
        Settings.theme = mode
    }

    function setAccent(color) {
        Settings.accent = color
    }

    Column {
        spacing: 9

        Label {
            text: qsTr("Appearance")
            role: "strong"
            color: Theme.textMuted
        }
        Segmented {
            objectName: "colorMode"
            value: Settings.theme
            options: [
                { value: "dark", icon: "moon", label: qsTr("Dark") },
                { value: "light", icon: "sun", label: qsTr("Light") },
                { value: "system", icon: "monitor", label: qsTr("Match system") }
            ]
            onPicked: mode => choices.setMode(mode)
        }
    }

    Column {
        spacing: 9

        Label {
            text: qsTr("Accent")
            role: "strong"
            color: Theme.textMuted
        }
        Row {
            spacing: 8

            Repeater {
                model: Settings.accentChoices

                T.AbstractButton {
                    id: swatch

                    required property var modelData
                    required property int index
                    readonly property bool current: Qt.colorEqual(Theme.accent, modelData.color)

                    objectName: "accent-" + index
                    width: 32
                    height: 32
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    scale: down ? Theme.pressScaleSmall : 1
                    onClicked: choices.setAccent(modelData.color)

                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name
                    Accessible.checked: current

                    Behavior on scale {
                        NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                    }

                    background: Rectangle {
                        radius: 10
                        color: swatch.modelData.color

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -4
                            radius: 14
                            color: "transparent"
                            border.width: 2
                            border.color: Theme.text
                            visible: swatch.current
                        }
                        // On the chosen swatch the ring goes outside the white one, so the
                        // keyboard is still seen there.
                        FocusRing {
                            visible: swatch.visualFocus
                            anchors.margins: swatch.current ? -7 : -3
                            ringRadius: swatch.current ? 14 : 10
                        }
                    }
                    contentItem: Item {
                        Icon {
                            anchors.centerIn: parent
                            visible: swatch.current
                            name: "check"
                            size: 16
                            color: Theme.accentInk
                        }
                    }

                    Tip {
                        text: swatch.modelData.name
                        // The color's name: with a controller there is no pointer, so the swatch it is on says it.
                        shown: (swatch.hovered || (Pad.active && swatch.activeFocus)) && !swatch.down
                    }
                }
            }
        }
    }
}
