import QtQuick
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Minecraft")
    intro: qsTr("Defaults for every instance. An instance can set its own value on its page, and that value wins.")
    legacyPage: "minecraft-settings"

    readonly property int total: Settings.systemMemoryMb
    readonly property int leftover: total - Settings.memoryMb

    SettingsGroup {
        title: qsTr("Memory")

        SettingRow {
            id: memoryRow
            label: qsTr("Memory for the game")
            description: qsTr("The most memory Minecraft may use. Big modpacks need more. Giving it far more than it needs does not make it faster.")
            keywords: "ram memory heap allocation gb xmx"
            store: Settings
            settingKey: "memoryMb"
            defaultText: SettingsText.memory(Settings.defaults.memoryMb)

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: SettingsText.memory(Settings.memoryMb)
                role: "heading"
                tabular: true
            }

            below: [
                SettingsMemorySlider {
                    name: memoryRow.label
                    valueMb: Settings.memoryMb
                    totalMb: Settings.systemMemoryMb
                    goodMinMb: Settings.recommendedMinMb
                    goodMaxMb: Settings.recommendedMaxMb
                    onMoved: mb => Settings.memoryMb = mb
                },
                SettingsNote {
                    tone: Settings.memoryMb < Settings.memoryFloorMb || pane.leftover < pane.total * 0.25 ? "warning" : "plain"
                    iconName: tone === "warning" ? "triangle-alert" : "memory-stick"
                    text: Settings.memoryMb < Settings.memoryFloorMb ? qsTr("Most modpacks will not start with less than %1.").arg(SettingsText.memory(Settings.memoryFloorMb))
                        : pane.leftover < pane.total * 0.25 ? qsTr("This leaves only %1 for Windows and everything else. The game can stutter when the PC runs out.").arg(SettingsText.memory(pane.leftover))
                        : Settings.memoryMb > Settings.recommendedMaxMb ? qsTr("More than most packs need. This PC has %1, so there is room.").arg(SettingsText.memory(pane.total))
                        : Settings.memoryMb < Settings.recommendedMinMb ? qsTr("Fine for vanilla and light packs. This PC has %1.").arg(SettingsText.memory(pane.total))
                        : qsTr("A good fit for most modpacks. This PC has %1.").arg(SettingsText.memory(pane.total))
                },
                SettingsOverrides {
                    settingKey: "memoryMb"
                }
            ]
        }
    }

    SettingsGroup {
        title: qsTr("Game window")

        SettingsChoiceRow {
            label: qsTr("Start the game")
            description: qsTr("How the Minecraft window opens. You can still switch in the game with F11.")
            keywords: "window fullscreen maximized resolution"
            store: Settings
            settingKey: "windowMode"
            choiceName: "windowMode"
            options: Settings.has.fullscreen === true ? [
                { value: "windowed", label: qsTr("In a window") },
                { value: "maximized", label: qsTr("Maximized") },
                { value: "fullscreen", label: qsTr("Fullscreen") }
            ] : [
                { value: "windowed", label: qsTr("In a window") },
                { value: "maximized", label: qsTr("Maximized") }
            ]

            notes: SettingsOverrides {
                settingKey: "windowMode"
            }
        }

        SettingRow {
            id: sizeRow
            label: qsTr("Window size")
            description: Settings.windowMode === "windowed" ? qsTr("Width and height of the game window in pixels.") : qsTr("Only used when the game starts in a window.")
            keywords: "resolution width height pixels 1280 720 1920 1080"
            store: Settings
            settingKeys: ["windowWidth", "windowHeight"]
            defaultText: Settings.defaults.windowWidth + " x " + Settings.defaults.windowHeight
            dim: Settings.windowMode !== "windowed"

            TextField {
                id: widthField
                objectName: "windowWidthField"
                width: 74
                horizontalAlignment: TextInput.AlignHCenter
                text: Settings.windowWidth
                validator: IntValidator { bottom: 320; top: 7680 }
                invalid: !acceptableInput
                Accessible.name: qsTr("Window width")
                onEditingFinished: {
                    if (acceptableInput)
                        Settings.windowWidth = parseInt(text)
                    text = Qt.binding(() => Settings.windowWidth)
                }
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: "x"
                color: Theme.textDim
            }
            TextField {
                id: heightField
                width: 74
                horizontalAlignment: TextInput.AlignHCenter
                text: Settings.windowHeight
                validator: IntValidator { bottom: 240; top: 4320 }
                invalid: !acceptableInput
                Accessible.name: qsTr("Window height")
                onEditingFinished: {
                    if (acceptableInput)
                        Settings.windowHeight = parseInt(text)
                    text = Qt.binding(() => Settings.windowHeight)
                }
            }
        }
    }

    SettingsGroup {
        title: qsTr("Java")
        caption: qsTr("Minecraft runs on Java. Different Minecraft versions need different Java versions.")

        SettingsToggleRow {
            label: qsTr("Let Portal manage Java")
            description: qsTr("Portal downloads the right Java for each Minecraft version and keeps it updated. Recommended unless you know you need something else.")
            keywords: "java jre jdk runtime automatic download temurin"
            store: Settings
            settingKey: "javaAutomatic"
            switchName: "javaAutomaticSwitch"

            notes: [
                SettingsNote {
                    readonly property var ready: Array.from(new Set(Settings.javaInstalls.filter(j => j.managed).map(j => j.name)))
                    visible: Settings.javaAutomatic
                    tone: ready.length > 0 ? "good" : "plain"
                    text: ready.length > 0 ? qsTr("Ready on this PC: %1.").arg(ready.join(", "))
                                           : qsTr("Portal downloads Java the first time an instance needs it.")
                },
                SettingsOverrides {
                    settingKey: "javaAutomatic"
                }
            ]
        }

        SettingsSelectRow {
            id: javaRow

            readonly property var chosen: Settings.javaInstalls.find(j => j.id === Settings.javaOverride) ?? null

            label: qsTr("Use this Java instead")
            description: Settings.javaAutomatic ? qsTr("Turn off the switch above to pick one yourself.")
                       : chosen ? chosen.path
                       : qsTr("Every instance starts with the Java you pick here, whatever its Minecraft version.")
            keywords: "java path override custom javaw executable"
            store: Settings
            settingKey: "javaOverride"
            dim: Settings.javaAutomatic
            selectWidth: 250
            options: [{ value: "", label: qsTr("Not chosen") }].concat(Settings.javaInstalls.map(j => ({ value: j.id, label: [j.name, [j.vendor, j.version].filter(t => t.length > 0).join(" ")].filter(t => t.length > 0).join(", ") })))

            notes: SettingsNote {
                visible: !Settings.javaAutomatic && Settings.javaOverride.length === 0
                tone: "warning"
                text: qsTr("No Java is chosen, so instances cannot start. Pick one, or let Portal manage Java.")
            }

            Button {
                text: qsTr("Browse")
                tip: qsTr("Point to a Java that is not in the list")
                onClicked: Settings.browseJava()
            }
        }

        SettingRow {
            label: qsTr("Java arguments")
            description: qsTr("Extra arguments handed to Java, and the checks Portal runs on the Java it finds. Rarely needed.")
            keywords: "jvm arguments flags args garbage collector advanced"

            Button {
                variant: "ghost"
                size: "sm"
                text: qsTr("Open")
                trailingIconName: "arrow-up-right"
                tip: qsTr("In the classic settings window")
                onClicked: App.openLegacy("settings", "java-settings")
            }
        }
    }

    SettingsGroup {
        title: qsTr("Game log")

        SettingsChoiceRow {
            label: qsTr("Show the game log window")
            description: qsTr("A window with everything the game prints while it runs. Handy when something breaks, noise the rest of the time.")
            keywords: "console output log crash window"
            store: Settings
            settingKey: "consoleMode"
            choiceName: "consoleMode"
            options: [
                { value: "never", label: qsTr("Never") },
                { value: "crash", label: qsTr("If the game crashes") },
                { value: "always", label: qsTr("Always") }
            ]
        }
    }
}
