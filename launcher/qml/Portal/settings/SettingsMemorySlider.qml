import QtQuick
import Portal
import "SettingsText.js" as SettingsText

// Memory picker. The track runs from 1 GB to everything this PC has, on a
// doubling scale so the common sizes are not squeezed into one corner. The
// band marks the range that suits most modpacks.
Item {
    id: mem

    property int valueMb: 4096
    property int totalMb: 16384
    property int goodMinMb: 4096
    property int goodMaxMb: 8192
    property string name: ""

    // Said once the handle is let go; each step on the way there would write the settings again.
    signal moved(int mb)

    // What the slider stands on, also while it is being dragged.
    readonly property int shownMb: slider.dragged ? toMb(slider.value) : valueMb
    readonly property int floorMb: 1024
    readonly property real span: Math.log2(Math.max(2, totalMb / floorMb))
    readonly property var ticks: {
        const out = []
        for (let mb = floorMb; mb < totalMb; mb *= 2)
            out.push(mb)
        out.push(totalMb)
        return out
    }

    function toPosition(mb) {
        return Math.max(0, Math.min(1, Math.log2(mb / floorMb) / span))
    }

    function toMb(position) {
        const raw = floorMb * Math.pow(2, position * span)
        const step = raw < 8192 ? 512 : 1024
        return Math.max(floorMb, Math.min(totalMb, Math.round(raw / step) * step))
    }

    function xFor(mb) {
        return 8 + toPosition(mb) * (width - 16)
    }

    function nudge(direction) {
        const step = (direction > 0 ? valueMb >= 8192 : valueMb > 8192) ? 1024 : 512
        moved(Math.max(floorMb, Math.min(totalMb, valueMb + direction * step)))
    }

    implicitHeight: 70
    width: parent ? parent.width : 0

    Label {
        x: Math.round(band.x + (band.width - width) / 2)
        y: 0
        text: qsTr("Recommended")
        role: "caption"
        color: Theme.textDim
    }

    Rectangle {
        id: band
        x: Math.round(mem.xFor(mem.goodMinMb))
        y: slider.y + Math.round((slider.height - height) / 2)
        width: Math.round(mem.xFor(mem.goodMaxMb) - mem.xFor(mem.goodMinMb))
        height: 14
        radius: 7
        color: Theme.accentWash
        border.width: 1
        border.color: Theme.accentLine
    }

    Slider {
        id: slider
        objectName: "memorySlider"
        y: 20
        width: parent.width
        from: 0
        to: 1
        value: mem.toPosition(mem.valueMb)
        Accessible.name: mem.name
        Accessible.description: SettingsText.memory(mem.shownMb)

        property bool dragged: false

        function take() {
            const mb = mem.toMb(value)
            dragged = false
            value = Qt.binding(() => mem.toPosition(mem.valueMb))
            mem.moved(mb)
        }

        onMoved: {
            if (pressed)
                dragged = true
            else
                take()
        }
        onPressedChanged: {
            if (!pressed && dragged)
                take()
        }
        Keys.onLeftPressed: mem.nudge(-1)
        Keys.onRightPressed: mem.nudge(1)
        // On a controller Up and Down go on to the rows above and below; Left and Right set it.
        Keys.onDownPressed: event => {
            event.accepted = !Pad.active
            if (event.accepted)
                mem.nudge(-1)
        }
        Keys.onUpPressed: event => {
            event.accepted = !Pad.active
            if (event.accepted)
                mem.nudge(1)
        }
    }

    Repeater {
        model: mem.ticks

        Item {
            required property int modelData
            required property int index

            x: Math.round(mem.xFor(modelData))
            y: slider.y + slider.height + 2

            Rectangle {
                x: 0
                width: 1
                height: 5
                color: Theme.lineStrong
            }
            Label {
                y: 9
                x: parent.index === mem.ticks.length - 1 ? -width + 8 : parent.index === 0 ? -4 : -Math.round(width / 2)
                text: parent.index === mem.ticks.length - 1 ? qsTr("%1, all of it").arg(SettingsText.memory(parent.modelData)) : SettingsText.memory(parent.modelData)
                role: "small"
                tabular: true
                color: Theme.textDim
            }
        }
    }
}
