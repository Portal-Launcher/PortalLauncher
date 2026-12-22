import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Performance")
    intro: qsTr("What Portal changes when it starts the game, in plain words. Switch off any part you do not want, and measure what it does on this PC.")

    // The instance the details and the measurement are about.
    property string exampleId: ""
    readonly property var example: {
        const picked = exampleId.length > 0 ? Library.byId(exampleId) : null
        if (picked)
            return picked
        let best = null
        for (const inst of Library.all) {
            if (inst.lastPlayed > 0 && (!best || inst.lastPlayed > best.lastPlayed))
                best = inst
        }
        return best ?? (Library.count > 0 ? Library.all[0] : null)
    }
    readonly property var plan: Runtime.planFor(example)
    readonly property var result: example ? Runtime.resultFor(example.instanceId) : null
    readonly property bool measuring: Runtime.benchState === "running"
    readonly property bool off: !Runtime.enabled

    // Names of the instances Portal is keeping in one state, for the status line.
    function keptNames(state) {
        return Object.keys(Runtime.readinessState)
            .filter(id => Runtime.readinessState[id] === state)
            .map(id => Library.byId(id)?.name ?? "")
            .filter(name => name.length > 0)
            .join(", ")
    }

    SettingsGroup {
        SettingsToggleRow {
            label: qsTr("Runtime boost")
            description: qsTr("Applies the tuning below every time you press Play. It never touches your worlds, your game settings or your mods folder.")
            keywords: "performance fps faster optimize optimise speed lag"
            store: Runtime
            settingKey: "enabled"
            switchName: "boostSwitch"
            iconName: "zap"
        }
    }

    SettingsGroup {
        SettingsToggleRow {
            id: instantRow
            label: qsTr("Keep the game ready")
            description: qsTr("Portal keeps a copy of the game started and waiting at the title screen, so Play opens it straight away.")
            keywords: "instant play ready waiting preload warm startup fast launch memory ram title screen"
            store: Runtime
            settingKey: "instantPlay"
            switchName: "instantPlaySwitch"
            sideText: qsTr("Uses about %1 while waiting").arg(SettingsText.memory(Runtime.instantPlayMemoryMb))
            iconName: "rocket"

            notes: [
                SettingsNote {
                    objectName: "instantPlayStatus"
                    visible: Runtime.instantPlay
                    iconName: Runtime.readyCount > 0 ? "circle-check" : "timer"
                    tone: Runtime.readyCount > 0 && Runtime.warmingCount === 0 ? "good" : "plain"
                    text: {
                        if (Runtime.keptIds.length === 0)
                            return qsTr("Nothing is waiting yet. Play a game and Portal keeps it ready for next time.")
                        const ready = pane.keptNames("ready")
                        const warming = pane.keptNames("warming")
                        let line = ready.length > 0 ? qsTr("Ready now: %1.").arg(ready) : ""
                        if (warming.length > 0)
                            line += (line.length > 0 ? " " : "") + qsTr("Getting ready: %1.").arg(warming)
                        return (line + " " + qsTr("Holding about %1 of memory.").arg(SettingsText.memory(Runtime.instantPlayUsedMb))).trim()
                    }
                },
                SettingsNote {
                    visible: !Runtime.instantPlay
                    iconName: "info"
                    text: qsTr("Off. Play starts the game from scratch each time, and no memory is held back.")
                },
                SettingsNote {
                    iconName: "boxes"
                    text: qsTr("Each instance can switch this on or off in its own settings.")
                }
            ]
        }
    }

    SettingsGroup {
        title: qsTr("What it does")

        SettingRow {
            label: qsTr("Show the details for")
            description: qsTr("Pick an instance and the rows below say exactly what the boost does for it.")
            keywords: "instance example"
            present: Library.count > 0

            Select {
                id: examplePicker
                objectName: "boostInstance"
                width: Math.min(260, pane.width - 32)
                popupWidth: 340
                searchable: Library.count > 8
                searchPlaceholder: qsTr("Search instances")
                model: Library.all
                textRole: "name"
                currentIndex: pane.example ? Library.all.indexOf(pane.example) : -1
                Accessible.name: qsTr("Instance to show details for")
                onActivated: index => {
                    pane.exampleId = Library.all[index].instanceId
                    currentIndex = Qt.binding(() => pane.example ? Library.all.indexOf(pane.example) : -1)
                }
            }
        }

        SettingsToggleRow {
            id: modsRow
            label: qsTr("Add performance mods")
            description: qsTr("Portal loads a short list of well-known mods aimed at speed, without changing how the game plays. They are kept outside your mods folder, so they never clutter it, and a mod your pack already has is left alone.")
            keywords: "sodium lithium ferritecore embeddium modernfix entity culling immediatelyfast mods optimization"
            store: Runtime
            settingKey: "addMods"
            quiet: true
            dim: pane.off
            iconName: "package-plus"

            below: Rectangle {
                visible: pane.example !== null
                width: parent.width
                height: modList.height + 20
                radius: Theme.radius
                color: Theme.window
                border.width: 1
                border.color: Theme.line

                Column {
                    id: modList
                    x: 12
                    y: 10
                    width: parent.width - 24
                    spacing: 7

                    Row {
                        spacing: 8

                        Label {
                            width: Math.min(implicitWidth, modList.width - versionTag.width - 8)
                            text: pane.example ? pane.example.name : ""
                            role: "strong"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            id: versionTag
                            text: pane.example ? pane.example.loader + " " + pane.example.mcVersion : ""
                            role: "meta"
                            color: pane.example ? Theme.loaderColor(pane.example.loader) : Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Label {
                        visible: pane.plan.mods.length === 0
                        width: parent.width
                        text: qsTr("This instance has no mod loader, so there is nothing to add. The other parts of the boost still apply.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }

                    Repeater {
                        model: pane.plan.mods

                        Item {
                            id: modLine

                            required property var modelData

                            width: modList.width
                            height: 20

                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: modLine.modelData.skipped ? "minus" : "plus"
                                size: 13
                                color: modLine.modelData.skipped ? Theme.textDim : Theme.accentText
                            }
                            Label {
                                id: modName
                                x: 22
                                anchors.verticalCenter: parent.verticalCenter
                                text: modLine.modelData.name
                                role: "small"
                                font.weight: Font.Medium
                                color: modLine.modelData.skipped ? Theme.textMuted : Theme.text
                            }
                            Label {
                                anchors.left: modName.right
                                anchors.leftMargin: 10
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                text: modLine.modelData.skipped ? qsTr("Already in this pack, so Portal leaves it alone") : modLine.modelData.does
                                role: "small"
                                color: modLine.modelData.skipped ? Theme.textDim : Theme.textMuted
                            }
                        }
                    }
                }
            }
        }

        SettingsToggleRow {
            label: qsTr("Pick Java and the garbage collector for each version")
            description: qsTr("Each Minecraft version is built for a certain Java. Portal picks it, along with the garbage collector, the part of Java that tidies memory.")
            keywords: "java gc zgc g1 garbage collector jvm arguments flags stutter"
            store: Runtime
            settingKey: "tuneJava"
            quiet: true
            dim: pane.off
            iconName: "coffee"

            notes: SettingsNote {
                visible: pane.example !== null
                iconName: "arrow-right"
                text: pane.example ? qsTr("%1 on Minecraft %2 gets %3 with %4.").arg(pane.example.name).arg(pane.example.mcVersion).arg(pane.plan.java).arg(pane.plan.collector) : ""
            }
        }

        SettingsToggleRow {
            label: qsTr("Keep a launch cache")
            description: qsTr("Java repeats a lot of work on every start. Portal saves that work after the first launch and reuses it on the later ones.")
            keywords: "startup launch cache cds class data sharing loading time"
            store: Runtime
            settingKey: "launchCache"
            quiet: true
            dim: pane.off
            iconName: "timer"

            notes: SettingsNote {
                iconName: "hard-drive"
                text: qsTr("The cache uses %1 of disk right now. Clear it any time under Storage.").arg(SettingsText.bytes(Runtime.launchCacheBytes))
            }
        }

        SettingsToggleRow {
            label: qsTr("Run the game on the fast graphics chip")
            description: Runtime.hasTwoGpus ? qsTr("This PC has two graphics chips, and Windows sometimes starts Minecraft on the weaker one. Portal asks Windows for the faster one.")
                                            : qsTr("This PC has one graphics chip, so there is nothing to choose. The switch does nothing here.")
            keywords: "gpu graphics card nvidia amd intel integrated dedicated discrete high performance"
            // Linux has its own switch for this, with the game's settings (Run on the dedicated graphics card); a Mac chooses by itself.
            present: Qt.platform.os === "windows"
            store: Runtime
            settingKey: "preferFastGpu"
            quiet: true
            dim: pane.off || !Runtime.hasTwoGpus
            iconName: "gpu"

            notes: SettingsNote {
                visible: Runtime.hasTwoGpus
                iconName: "arrow-right"
                text: qsTr("Minecraft runs on the %1 instead of the %2.").arg(Runtime.fastGpu).arg(Runtime.slowGpu)
            }
        }

        SettingsToggleRow {
            label: qsTr("Favour fast cores and raise priority while playing")
            description: qsTr("Keeps the game on your processor's performance cores and tells Windows it comes first. Other apps may slow down a little until you close the game.")
            keywords: "cpu cores priority affinity processor efficiency performance p-core e-core"
            present: Qt.platform.os === "windows"
            store: Runtime
            settingKey: "prioritize"
            quiet: true
            dim: pane.off
            iconName: "cpu"

            notes: SettingsNote {
                iconName: "arrow-right"
                text: Runtime.efficiencyCores > 0 ? qsTr("%1: the game gets the %2 performance cores, not the %3 efficiency cores.").arg(Runtime.cpuName).arg(Runtime.performanceCores).arg(Runtime.efficiencyCores)
                                                  : qsTr("%1 has only one kind of core, so Portal just raises the priority.").arg(Runtime.cpuName)
            }
        }
    }

    SettingsGroup {
        title: qsTr("Does it help?")

        SettingRow {
            id: measureRow
            label: qsTr("Measure on this PC")
            description: pane.example ? qsTr("Portal starts %1 twice in a test world, once without the boost and once with it, and compares. It takes about three minutes, and the game window opens and closes by itself.").arg(pane.example.name)
                                      : qsTr("Make an instance first, then Portal can measure what the boost does for it.")
            keywords: "benchmark test fps startup measure compare before after"
            iconName: "gauge"

            Button {
                objectName: "measureButton"
                visible: !pane.measuring
                enabled: pane.example !== null
                iconName: pane.result ? "rotate-cw" : "play"
                text: pane.result ? qsTr("Measure again") : qsTr("Measure")
                onClicked: Runtime.measure(pane.example.instanceId)
            }
            Button {
                visible: pane.measuring
                text: qsTr("Stop")
                onClicked: Runtime.cancelMeasure()
            }

            below: [
                Column {
                    visible: pane.measuring
                    width: parent.width
                    spacing: 8

                    ProgressBar {
                        width: parent.width
                        value: Runtime.benchProgress
                    }
                    Label {
                        width: parent.width
                        text: {
                            switch (Runtime.benchStage) {
                            case "baselineStart": return qsTr("Step 1 of 4: starting the game without the boost")
                            case "baselinePlay": return qsTr("Step 2 of 4: flying through the test world without the boost")
                            case "boostStart": return qsTr("Step 3 of 4: starting the game with the boost")
                            default: return qsTr("Step 4 of 4: flying through the test world with the boost")
                            }
                        }
                        role: "small"
                        color: Theme.textMuted
                    }
                },
                SettingsNote {
                    visible: !pane.measuring && pane.result !== null
                    iconName: "ruler"
                    text: pane.result && pane.example ? qsTr("Measured on this PC %1, with %2. Other packs and other PCs will give other numbers.").arg(Format.ago(pane.result.at).toLowerCase()).arg(pane.example.name) : ""
                },
                SettingsCompareBars {
                    visible: !pane.measuring && pane.result !== null
                    result: pane.result
                },
                SettingsNote {
                    visible: !pane.measuring && pane.result === null && pane.example !== null
                    iconName: "info"
                    text: qsTr("Nothing measured for this instance yet. Until you measure, Portal makes no claim about how much the boost helps.")
                }
            ]
        }
    }
}
