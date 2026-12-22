import QtQuick
import Portal
import Portal.Backend
import "Units.js" as Units

// Nothing is asked here. The step shows what this PC has and what the launcher
// decided from it; each decision can be changed in place. The decisions are
// the launcher's own settings, the ones the Settings page shows. What the
// system would not tell is left out, and so is the runtime boost while this
// build has none.
SetupStep {
    id: step

    property string editing: ""    // which decision is open: memory, java, boost

    readonly property var hw: Setup.hardware
    readonly property var specList: {
        const out = []
        if (hw.cpu)
            out.push({ icon: "cpu", label: qsTr("Processor"), value: hw.cpu, small: false,
                       detail: hw.cores > 0 ? qsTr("%1 cores, %2 threads").arg(hw.cores).arg(hw.threads) : hw.threads > 0 ? qsTr("%1 threads").arg(hw.threads) : "" })
        if (hw.gpu)
            out.push({ icon: "gpu", label: qsTr("Graphics"), value: hw.gpu, small: false,
                       detail: hw.vramMb > 0 ? qsTr("%1 of video memory").arg(Units.memory(Math.round(hw.vramMb / 512) * 512)) : "" })
        if (hw.memoryMb > 0)
            out.push({ icon: "memory-stick", label: qsTr("Memory"), value: Units.memory(Math.round(hw.memoryMb / 1024) * 1024), small: true, detail: qsTr("installed") })
        return out
    }

    title: qsTr("Performance")
    lead: qsTr("Portal set these from what this PC has. Change anything that looks wrong.")
    bodyNatural: decisionsPanel.height

    function primary() {
        editing = ""
        host.next()
    }

    component Decision: Item {
        id: decision

        property string key
        property string iconName
        property string title
        property string detail
        property string value
        property bool last: false
        default property alias editor: editorSlot.data

        readonly property bool open: step.editing === key

        width: parent.width
        // a long explanation wraps and the row grows with it
        height: Math.max(step.compact ? 66 : 78, texts.height + 28)

        Rectangle {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            height: 36
            radius: 9
            color: Theme.raised

            Icon {
                anchors.centerIn: parent
                name: decision.iconName
                size: 17
                color: Theme.textMuted
            }
        }
        Column {
            id: texts
            x: 66
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - side.width - 36
            spacing: 2

            Label {
                width: parent.width
                text: decision.title
                role: "strong"
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: decision.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
        Row {
            id: side
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

            Label {
                anchors.verticalCenter: parent.verticalCenter
                visible: !decision.open
                text: decision.value
                role: "title"
            }
            Row {
                id: editorSlot
                anchors.verticalCenter: parent.verticalCenter
                visible: decision.open
                spacing: 12
            }
            Button {
                objectName: "change-" + decision.key
                anchors.verticalCenter: parent.verticalCenter
                variant: decision.open ? "secondary" : "ghost"
                size: "sm"
                text: decision.open ? qsTr("Done") : qsTr("Change")
                Accessible.name: decision.open ? qsTr("Done changing %1").arg(decision.title) : qsTr("Change %1").arg(decision.title)
                onClicked: step.editing = decision.open ? "" : decision.key
            }
        }
        Rectangle {
            visible: !decision.last
            x: 16
            anchors.bottom: parent.bottom
            width: parent.width - 32
            height: 1
            color: Theme.line
        }
    }

    // What this PC has, at the head of the panel: over the picture its small words were hard to read.
    Row {
        id: specs
        readonly property real pad: step.specList.length > 0 ? (step.compact ? 16 : 22) : 0
        z: 1
        // Its icons and words stand on the same lines as those of the rows below.
        x: 25
        y: pad
        width: parent.width - 49
        spacing: 12

        Repeater {
            model: step.specList

            Item {
                id: spec

                required property var modelData
                required property int index

                // the memory tile says little, so the two long names get the room
                width: modelData.small ? Math.round((specs.width - 24) * 0.2) : Math.round((specs.width - 24) * 0.4)
                height: specText.height

                Icon {
                    y: 3
                    name: spec.modelData.icon
                    size: 18
                    color: Theme.textDim
                }
                Column {
                    id: specText
                    x: 41
                    width: parent.width - x
                    spacing: 2

                    Label {
                        width: parent.width
                        text: spec.modelData.value
                        role: "title"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        width: parent.width
                        text: spec.modelData.detail.length > 0 ? spec.modelData.label + ", " + spec.modelData.detail : spec.modelData.label
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }
    }

    // What was decided from it.
    Panel {
        id: decisionsPanel
        width: parent.width
        height: decisions.y + decisions.height

        Rectangle {
            visible: step.specList.length > 0
            x: 16
            y: decisions.y
            width: parent.width - 32
            height: 1
            color: Theme.line
        }

        Column {
            id: decisions
            y: step.specList.length > 0 ? specs.height + 2 * specs.pad : 0
            width: parent.width

            Decision {
                key: "memory"
                iconName: "memory-stick"
                title: qsTr("Memory for Minecraft")
                detail: (Settings.systemMemoryMb > 0 ? (Qt.platform.os === "windows" ? qsTr("How much of this PC's %1 Minecraft may use. Windows keeps the rest.") : qsTr("How much of this PC's %1 Minecraft may use. Your system keeps the rest.")).arg(Units.memory(Math.round(Settings.systemMemoryMb / 1024) * 1024))
                        : (Qt.platform.os === "windows" ? qsTr("How much memory Minecraft may use. Windows keeps the rest.") : qsTr("How much memory Minecraft may use. Your system keeps the rest.")))
                    + (Setup.memoryAdjusted ? " " + qsTr("Portal chose this from the memory this PC has.") : "")
                value: Units.memory(Settings.memoryMb)

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Units.memory(Settings.memoryMb)
                    role: "title"
                    tabular: true
                    width: 52
                    horizontalAlignment: Text.AlignRight
                }
                Slider {
                    id: memory
                    objectName: "memorySlider"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 220
                    // a very small PC has a ceiling under the usual floor
                    from: Math.min(Settings.memoryFloorMb, Math.max(1024, Settings.memoryCeilingMb - 512))
                    to: Math.max(Settings.memoryCeilingMb, Settings.memoryMb, from + 512)
                    stepSize: 512
                    snapMode: Slider.SnapAlways
                    Accessible.name: qsTr("Memory for Minecraft")
                    onMoved: Settings.memoryMb = value

                    Binding {
                        target: memory
                        property: "value"
                        value: Settings.memoryMb
                    }
                }
            }
            Decision {
                key: "java"
                last: !boostDecision.visible
                iconName: "coffee"
                title: qsTr("Java")
                detail: Settings.javaAutomatic ? qsTr("Each Minecraft version gets the Java it needs the first time you play it. Nothing to install now.")
                    : qsTr("Portal uses the Java you point it to in Settings and downloads none.")
                value: Settings.javaAutomatic ? qsTr("Automatic") : qsTr("You manage it")

                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    value: Settings.javaAutomatic
                    options: [
                        { value: true, label: qsTr("Automatic") },
                        { value: false, label: qsTr("I'll manage it") }
                    ]
                    onPicked: on => Settings.javaAutomatic = on
                }
            }
            // Only when the runtime is part of this build; nothing is promised before then.
            Decision {
                id: boostDecision

                readonly property bool on: Runtime.available && Runtime.enabled === true

                key: "boost"
                last: true
                visible: Runtime.available
                iconName: "zap"
                title: qsTr("Runtime boost")
                detail: qsTr("Starts the game with tuned memory and garbage collection settings, which cuts stutter and load times in modded packs.")
                value: on ? qsTr("On") : qsTr("Off")

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: boostDecision.on ? qsTr("On") : qsTr("Off")
                    role: "title"
                }
                Switch {
                    id: boost
                    objectName: "boostSwitch"
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Runtime boost")
                    onToggled: Runtime.enabled = checked

                    Binding {
                        target: boost
                        property: "checked"
                        value: boostDecision.on
                    }
                }
            }
        }
    }
}
