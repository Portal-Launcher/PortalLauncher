import QtQuick
import Portal

// A small set of exclusive options with a thumb that slides between them.
// options: [{ value, icon, label, tip }]
Rectangle {
    id: seg

    property var options: []
    // What is in force, and only the caller changes it: a press asks for another one through
    // `picked`. So the thumb can never stand on a choice nobody took over.
    property var value
    // It stands on a picture, which is as dark in the light look as in the dark one.
    property bool onArt: false
    signal picked(var value)

    readonly property int currentIndex: {
        for (let i = 0; i < options.length; i++) {
            if (options[i].value === value)
                return i
        }
        return 0
    }

    readonly property color ink: onArt ? Theme.onArt : Theme.text
    readonly property color inkDim: onArt ? Theme.onArtMuted : Theme.textDim

    implicitHeight: Theme.controlHeight
    implicitWidth: row.implicitWidth + 6
    radius: Theme.radius
    // Dense enough for its words over something white, such as a pair of shoes.
    color: onArt ? Theme.artPlateHover : Theme.raised
    border.width: 1
    border.color: onArt ? Theme.onArtLine : Theme.line

    Rectangle {
        id: thumb
        // Asked again as each option is made: the first one is chosen before it is there.
        property int made: 0
        readonly property Item target: made > 0 ? repeater.itemAt(seg.currentIndex) : null
        // It slides between options, not into place when the page opens.
        property bool settled: false
        Component.onCompleted: settled = true
        x: target ? row.x + target.x : 3
        y: 3
        width: target ? target.width : 0
        height: seg.height - 6
        radius: Theme.radius - 2
        color: seg.onArt ? Theme.onArtWashHover : Theme.pressed

        Behavior on x {
            enabled: thumb.settled
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on width {
            enabled: thumb.settled
            NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }

    Row {
        id: row
        x: 3
        y: 3
        height: seg.height - 6

        Repeater {
            id: repeater
            model: seg.options
            onItemAdded: thumb.made++
            onItemRemoved: thumb.made++

            IconButton {
                id: segment

                required property var modelData
                required property int index
                objectName: seg.objectName.length > 0 ? seg.objectName + "-" + modelData.value : ""

                extent: seg.height - 6
                width: modelData.label ? labelText.implicitWidth + (modelData.icon ? 40 : 22) + (countText.visible ? countText.implicitWidth + 6 : 0) : extent
                iconName: modelData.icon || ""
                iconSize: 15
                tip: modelData.tip || ""
                iconColor: seg.currentIndex === index || hovered ? seg.ink : seg.inkDim
                background: Item {
                    // Under the thumb nothing shows; any other segment steps up like a button.
                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radius - 2
                        color: seg.currentIndex === segment.index ? "transparent" : segment.down ? (seg.onArt ? Theme.onArtWashDown : Theme.pressed) : segment.hovered ? (seg.onArt ? Theme.onArtWash : Theme.hover) : "transparent"

                        Behavior on color {
                            ColorAnimation { duration: Theme.fast }
                        }
                    }
                    FocusRing {
                        visible: parent.parent.visualFocus
                        ringRadius: Theme.radius - 2
                    }
                }
                contentItem: Item {
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Icon {
                            visible: !!modelData.icon
                            name: modelData.icon || ""
                            size: 15
                            color: seg.currentIndex === index || segment.hovered ? seg.ink : seg.inkDim
                            anchors.verticalCenter: parent.verticalCenter

                            Behavior on color {
                                ColorAnimation { duration: Theme.fast }
                            }
                        }
                        Label {
                            id: labelText
                            visible: !!modelData.label
                            text: modelData.label || ""
                            role: "small"
                            font.weight: Font.Medium
                            color: seg.currentIndex === index || segment.hovered ? seg.ink : seg.onArt ? Theme.onArtMuted : Theme.textMuted

                            Behavior on color {
                                ColorAnimation { duration: Theme.fast }
                            }
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        // Optional: options may carry a count, shown dimmer after the label.
                        Label {
                            id: countText
                            visible: modelData.count !== undefined && modelData.count !== null
                            text: visible ? Number(modelData.count).toLocaleString(Qt.locale(), "f", 0) : ""
                            role: "small"
                            tabular: true
                            color: seg.inkDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }
                Accessible.name: modelData.tip || modelData.label || ""
                onClicked: seg.picked(modelData.value)
            }
        }
    }
}
