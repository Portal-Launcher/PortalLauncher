import QtQuick
import Portal

// Compact color picker for the skin editor: a saturation and brightness field,
// a hue strip, and the hex value. The ramps in here are the color space
// itself, not decoration.
Item {
    id: picker

    // Hue is kept on its own so it survives a trip through grey or black.
    property real hue: 0.75
    property real sat: 0.58
    property real val: 1.0
    readonly property color value: Qt.hsva(hue, sat, val, 1)

    signal edited()

    function setColor(c) {
        if (c.hsvSaturation > 0.001 && c.hsvValue > 0.001 && c.hsvHue >= 0)
            hue = c.hsvHue
        sat = c.hsvSaturation
        val = c.hsvValue
    }

    function hex(c) {
        const part = v => {
            const t = Math.round(v * 255).toString(16)
            return t.length < 2 ? "0" + t : t
        }
        return ("#" + part(c.r) + part(c.g) + part(c.b)).toUpperCase()
    }

    implicitHeight: field.height + 10 + strip.height + 12 + Theme.controlHeight

    Item {
        id: field
        objectName: "colorField"
        width: parent.width
        height: Math.round(Math.min(132, parent.width * 0.62))
        activeFocusOnTab: true

        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Saturation and brightness")

        function take(x, y) {
            picker.sat = Math.max(0, Math.min(1, x / width))
            picker.val = Math.max(0, Math.min(1, 1 - y / height))
            picker.edited()
        }

        // With a controller the arrows would never leave a field that uses all four, so they move on
        // past it until A says they are for the color; A or B again gives them back. The right stick
        // moves the color either way.
        property bool padEditing: false
        readonly property bool padArrows: padEditing
        onActiveFocusChanged: if (!activeFocus) padEditing = false

        function padScroll(x, y) {
            picker.sat = Math.max(0, Math.min(1, picker.sat + x * 0.012))
            picker.val = Math.max(0, Math.min(1, picker.val - y * 0.012))
            picker.edited()
            return true
        }

        Keys.onPressed: event => {
            if (Pad.active && !event.isAutoRepeat) {
                const press = event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space
                if (press || (event.key === Qt.Key_Escape && field.padEditing)) {
                    field.padEditing = press && !field.padEditing
                    event.accepted = true
                    return
                }
            }
            if (Pad.active && !field.padEditing)
                return
            const step = event.modifiers & Qt.ShiftModifier ? 0.1 : 0.02
            if (event.key === Qt.Key_Left)
                picker.sat = Math.max(0, picker.sat - step)
            else if (event.key === Qt.Key_Right)
                picker.sat = Math.min(1, picker.sat + step)
            else if (event.key === Qt.Key_Up)
                picker.val = Math.min(1, picker.val + step)
            else if (event.key === Qt.Key_Down)
                picker.val = Math.max(0, picker.val - step)
            else
                return
            picker.edited()
            event.accepted = true
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            color: Qt.hsva(picker.hue, 1, 1, 1)
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 1) }
                GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0) }
                GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 1) }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            color: "transparent"
            border.width: 1
            border.color: Theme.lineStrong
        }

        Rectangle {
            x: Math.round(picker.sat * field.width) - 8
            y: Math.round((1 - picker.val) * field.height) - 8
            width: 16
            height: 16
            radius: 8
            color: "#000000"
            // Larger while a controller's arrows are moving it.
            scale: field.padEditing ? 1.375 : 1

            Behavior on scale {
                enabled: !Theme.reduceMotion
                NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: 7
                color: "#ffffff"

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2
                    radius: 5
                    color: picker.value
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            anchors.margins: -6
            preventStealing: true
            cursorShape: Qt.CrossCursor
            onPressed: mouse => {
                field.forceActiveFocus()
                field.take(mouse.x - 6, mouse.y - 6)
            }
            onPositionChanged: mouse => field.take(mouse.x - 6, mouse.y - 6)
        }

        FocusRing {
            visible: field.activeFocus
        }
    }

    Item {
        id: strip
        objectName: "colorHue"
        anchors.top: field.bottom
        anchors.topMargin: 10
        width: parent.width
        height: 14
        activeFocusOnTab: true

        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Hue")

        function take(x) {
            picker.hue = Math.max(0, Math.min(0.9999, x / width))
            picker.edited()
        }

        // Like a slider: a controller's Left and Right come here, Up and Down move on. The right stick
        // moves the hue too.
        property bool padArrows: true
        function padScroll(x, y) {
            if (Math.abs(x) < 0.01)
                return true
            picker.hue = Math.max(0, Math.min(0.9999, picker.hue + x * 0.006))
            picker.edited()
            return true
        }

        Keys.onPressed: event => {
            const step = event.modifiers & Qt.ShiftModifier ? 0.05 : 0.01
            if (event.key === Qt.Key_Left)
                picker.hue = Math.max(0, picker.hue - step)
            else if (event.key === Qt.Key_Right)
                picker.hue = Math.min(0.9999, picker.hue + step)
            else
                return
            picker.edited()
            event.accepted = true
        }

        Rectangle {
            anchors.fill: parent
            radius: 7
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0 / 6; color: Qt.hsva(0 / 6, 1, 1, 1) }
                GradientStop { position: 1 / 6; color: Qt.hsva(1 / 6, 1, 1, 1) }
                GradientStop { position: 2 / 6; color: Qt.hsva(2 / 6, 1, 1, 1) }
                GradientStop { position: 3 / 6; color: Qt.hsva(3 / 6, 1, 1, 1) }
                GradientStop { position: 4 / 6; color: Qt.hsva(4 / 6, 1, 1, 1) }
                GradientStop { position: 5 / 6; color: Qt.hsva(5 / 6, 1, 1, 1) }
                GradientStop { position: 1; color: Qt.hsva(0.9999, 1, 1, 1) }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: 7
            color: "transparent"
            border.width: 1
            border.color: Theme.lineStrong
        }

        Rectangle {
            x: Math.round(picker.hue * strip.width) - 8
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            radius: 8
            color: "#000000"

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: 7
                color: "#ffffff"

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 2
                    radius: 5
                    color: Qt.hsva(picker.hue, 1, 1, 1)
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            anchors.margins: -6
            preventStealing: true
            onPressed: mouse => {
                strip.forceActiveFocus()
                strip.take(mouse.x - 6)
            }
            onPositionChanged: mouse => strip.take(mouse.x - 6)
        }

        FocusRing {
            visible: strip.activeFocus
            ringRadius: 7
        }
    }

    Row {
        anchors.top: strip.bottom
        anchors.topMargin: 12
        width: parent.width
        spacing: 8

        Rectangle {
            width: Theme.controlHeight
            height: Theme.controlHeight
            radius: Theme.radius
            color: picker.value
            border.width: 1
            border.color: Theme.lineStrong

            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Current color %1").arg(picker.hex(picker.value))
        }
        TextField {
            id: hexField
            objectName: "colorHex"
            width: parent.width - Theme.controlHeight - 8
            font.family: Theme.fontMono
            font.capitalization: Font.AllUppercase
            maximumLength: 7
            placeholderText: qsTr("Hex color")
            validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{0,6}/ }

            function showValue() {
                if (!activeFocus)
                    text = picker.hex(picker.value)
            }

            Component.onCompleted: showValue()
            onActiveFocusChanged: showValue()
            onTextEdited: {
                const digits = text.replace("#", "")
                if (digits.length === 6) {
                    picker.setColor(Qt.color("#" + digits))
                    picker.edited()
                }
            }
            onAccepted: {
                focus = false
                showValue()
            }

            Connections {
                target: picker
                function onValueChanged() {
                    hexField.showValue()
                }
            }
        }
    }
}
