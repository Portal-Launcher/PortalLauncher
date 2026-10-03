import QtQuick
import Portal
import Portal.Backend
import "Units.js" as Units

// Nothing is asked here. The step shows what this PC has and what the launcher
// decided from it; each decision can be changed in place.
SetupStep {
    id: step

    property string editing: ""    // which decision is open: memory, java, boost

    readonly property var hw: Setup.hardware

    title: qsTr("Performance")
    lead: qsTr("No questions here. Portal looked at this PC and set itself up; change anything that looks wrong.")
    bodyNatural: specs.height + (compact ? 6 : 14) + decisionsPanel.height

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

    // What this PC has.
    Row {
        id: specs
        width: parent.width
        spacing: 12

        Repeater {
            model: [
                { icon: "cpu", label: qsTr("Processor"), value: step.hw.cpu, detail: qsTr("%1 cores, %2 threads").arg(step.hw.cores).arg(step.hw.threads) },
                { icon: "gpu", label: qsTr("Graphics"), value: step.hw.gpu, detail: qsTr("%1 of video memory").arg(Units.memory(step.hw.vramMb)) },
                { icon: "memory-stick", label: qsTr("Memory"), value: Units.memory(step.hw.memoryMb), detail: qsTr("installed") }
            ]

            Item {
                id: spec

                required property var modelData
                required property int index

                // the memory tile says little, so the two long names get the room
                width: index === 2 ? Math.round((specs.width - 24) * 0.2) : Math.round((specs.width - 24) * 0.4)
                height: Math.max(step.compact ? 50 : 58, specText.height + 8)

                Icon {
                    y: 3
                    name: spec.modelData.icon
                    size: 18
                    color: Theme.textDim
                }
                Column {
                    id: specText
                    x: 32
                    width: parent.width - 32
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
                        text: spec.modelData.label + ", " + spec.modelData.detail
                        role: "small"
                        color: Theme.textDim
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
        anchors.top: specs.bottom
        anchors.topMargin: step.compact ? 6 : 14
        width: parent.width
        height: decisions.height

        Column {
            id: decisions
            width: parent.width

            Decision {
                key: "memory"
                iconName: "memory-stick"
                title: qsTr("Memory for Minecraft")
                detail: qsTr("How much of this PC's %1 Minecraft may use. Windows keeps the rest.").arg(Units.memory(step.hw.memoryMb))
                value: Units.memory(Setup.memoryMb)

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Units.memory(Setup.memoryMb)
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
                    from: Setup.memoryMinMb
                    to: Setup.memoryMaxMb
                    stepSize: 512
                    snapMode: Slider.SnapAlways
                    Accessible.name: qsTr("Memory for Minecraft")
                    onMoved: Setup.memoryMb = value

                    Binding {
                        target: memory
                        property: "value"
                        value: Setup.memoryMb
                    }
                }
            }
            Decision {
                key: "java"
                iconName: "coffee"
                title: qsTr("Java")
                detail: qsTr("Each Minecraft version gets the Java it needs the first time you play it. Nothing to install now.")
                value: Setup.autoJava ? qsTr("Automatic") : qsTr("You manage it")

                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    value: Setup.autoJava
                    options: [
                        { value: true, label: qsTr("Automatic") },
                        { value: false, label: qsTr("I'll manage it") }
                    ]
                    onPicked: on => Setup.autoJava = on
                }
            }
            Decision {
                key: "boost"
                last: true
                iconName: "zap"
                title: qsTr("Runtime boost")
                detail: qsTr("Starts the game with tuned memory and garbage collection settings, which cuts stutter and load times in modded packs.")
                value: Setup.runtimeBoost ? qsTr("On") : qsTr("Off")

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Setup.runtimeBoost ? qsTr("On") : qsTr("Off")
                    role: "title"
                }
                Switch {
                    id: boost
                    objectName: "boostSwitch"
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.name: qsTr("Runtime boost")
                    onToggled: Setup.runtimeBoost = checked

                    Binding {
                        target: boost
                        property: "checked"
                        value: Setup.runtimeBoost
                    }
                }
            }
        }
    }
}
