import QtQuick
import Portal
import Portal.Backend
import "SettingsText.js" as SettingsText

SettingsSection {
    id: pane

    title: qsTr("Minecraft")
    intro: qsTr("Defaults for every instance. An instance can set its own value on its page, and that value wins.")

    readonly property var more: SettingsUi.more
    // Portal Runtime picks the garbage collector itself while its boost is on.
    readonly property bool runtimeTunes: Runtime.available === true && Runtime.enabled === true && Runtime.tuneJava === true

    readonly property int total: Settings.systemMemoryMb
    // Follows the handle while the memory slider is dragged.
    readonly property int memoryMb: memorySlider.shownMb
    readonly property int leftover: total - memoryMb
    // Every instance that keeps any value of its own, once each.
    readonly property int ownInstances: {
        const seen = {}
        for (const key of Object.keys(Settings.overrides)) {
            for (const one of Settings.overrides[key])
                seen[one.instanceId] = true
        }
        return Object.keys(seen).length
    }
    readonly property var javaReady: Array.from(new Set(Settings.javaInstalls.filter(j => j.managed).map(j => j.name)))
    readonly property var javaChosen: Settings.javaInstalls.find(j => j.id === Settings.javaOverride) ?? null

    // What a new instance gets on this PC, before any row below.
    facts: SettingsFacts {
        SettingsFact {
            label: qsTr("Memory")
            value: SettingsText.memory(pane.memoryMb)
            detail: pane.total > 0 ? qsTr("of %1 on this PC").arg(SettingsText.memory(pane.total)) : ""
            meter: Rectangle {
                visible: pane.total > 0
                width: parent ? parent.width : 0
                height: 3
                radius: 1.5
                color: Theme.hover

                Rectangle {
                    width: Math.min(1, pane.memoryMb / Math.max(1, pane.total)) * parent.width
                    height: parent.height
                    radius: parent.radius
                    color: Theme.accent
                }
            }
        }
        SettingsFact {
            label: qsTr("Java")
            display: false
            value: Settings.javaAutomatic ? qsTr("Picked by Portal") : pane.javaChosen ? (pane.javaChosen.version.length > 0 ? pane.javaChosen.name + " " + pane.javaChosen.version : SettingsText.javaName(pane.javaChosen.path)) : qsTr("None chosen")
            valueColor: !Settings.javaAutomatic && pane.javaChosen === null ? Theme.warning : Theme.text
            detail: Settings.javaAutomatic ? (pane.javaReady.length > 0 ? qsTr("Ready: %1").arg(pane.javaReady.join(", ")) : qsTr("Downloaded when first needed"))
                  : pane.javaChosen ? (pane.javaChosen.vendor.length > 0 ? pane.javaChosen.vendor : qsTr("Chosen by hand")) : qsTr("Instances cannot start")
        }
        SettingsFact {
            label: qsTr("Game window")
            display: false
            value: Settings.windowMode === "windowed" ? qsTr("%1 x %2").arg(Settings.windowWidth).arg(Settings.windowHeight)
                 : Settings.windowMode === "maximized" ? qsTr("Maximized") : qsTr("Fullscreen")
            detail: Settings.windowMode === "windowed" ? qsTr("In a window") : ""
        }
        SettingsFact {
            label: qsTr("Own values")
            value: String(pane.ownInstances)
            detail: qsTr("instances set some of their own", "", pane.ownInstances)
            valueColor: pane.ownInstances > 0 ? Theme.accentText : Theme.text
        }
    }

    SettingsGroup {
        title: qsTr("Memory")

        SettingRow {
            id: memoryRow
            label: qsTr("Memory for the game")
            answers: qsTr("more memory; how much ram; give minecraft more ram; out of memory")
            description: qsTr("The most memory Minecraft may use. Big modpacks need more. Giving it far more than it needs does not make it faster.")
            keywords: "ram memory heap allocation gb xmx"
            store: Settings
            settingKey: "memoryMb"
            defaultText: SettingsText.memory(Settings.defaults.memoryMb)
            describe: values => SettingsText.memory(values[0])
            showOverrides: false

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: SettingsText.memory(pane.memoryMb)
                role: "heading"
                tabular: true
            }

            below: [
                SettingsMemorySlider {
                    id: memorySlider
                    name: memoryRow.label
                    valueMb: Settings.memoryMb
                    totalMb: Settings.systemMemoryMb
                    goodMinMb: Settings.recommendedMinMb
                    goodMaxMb: Settings.recommendedMaxMb
                    onMoved: mb => Settings.memoryMb = mb
                },
                SettingsNote {
                    tone: pane.memoryMb < Settings.memoryFloorMb || pane.leftover < pane.total * 0.25 ? "warning" : "plain"
                    iconName: tone === "warning" ? "triangle-alert" : "memory-stick"
                    text: pane.memoryMb < Settings.memoryFloorMb ? qsTr("Most modpacks will not start with less than %1.").arg(SettingsText.memory(Settings.memoryFloorMb))
                        : pane.leftover < pane.total * 0.25 ? (Qt.platform.os === "windows" ? qsTr("This leaves only %1 for Windows and everything else. The game can stutter when the PC runs out.") : qsTr("This leaves only %1 for your system and everything else. The game can stutter when the PC runs out.")).arg(SettingsText.memory(pane.leftover))
                        : pane.memoryMb > Settings.recommendedMaxMb ? qsTr("More than most packs need. This PC has %1, so there is room.").arg(SettingsText.memory(pane.total))
                        : pane.memoryMb < Settings.recommendedMinMb ? qsTr("Fine for vanilla and light packs. This PC has %1.").arg(SettingsText.memory(pane.total))
                        : qsTr("A good fit for most modpacks. This PC has %1.").arg(SettingsText.memory(pane.total))
                },
                SettingsOverrides {
                    settingKey: "memoryMb"
                }
            ]
        }

        SettingsNumberRow {
            label: qsTr("Memory to start with")
            description: qsTr("What Java takes the moment the game starts, before it grows towards the amount above.")
            keywords: "minimum memory xms initial heap starting ram"
            store: pane.more
            settingKey: "minMemoryMb"
            from: 128
            to: Math.max(128, Settings.memoryMb)
            unit: qsTr("MB")
        }

        SettingsToggleRow {
            label: qsTr("Warn when the PC is short on memory")
            description: qsTr("Before a launch, Portal checks that the PC really has as much memory free as the game is given, and tells you when it does not.")
            keywords: "low memory warning check available ram"
            store: pane.more
            settingKey: "lowMemoryWarning"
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
        }

        SettingRow {
            id: sizeRow
            label: qsTr("Window size")
            answers: qsTr("game resolution; game window size")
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
                        Settings.windowWidth = Number.fromLocaleString(Qt.locale(validator.locale), text)
                    text = Qt.binding(() => Settings.windowWidth)
                }
                // Text that is no such number never counts as finished: the old one comes back.
                onActiveFocusChanged: {
                    if (!activeFocus && !acceptableInput)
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
                        Settings.windowHeight = Number.fromLocaleString(Qt.locale(validator.locale), text)
                    text = Qt.binding(() => Settings.windowHeight)
                }
                onActiveFocusChanged: {
                    if (!activeFocus && !acceptableInput)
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
                    visible: Settings.javaAutomatic
                    tone: pane.javaReady.length > 0 ? "good" : "plain"
                    text: pane.javaReady.length > 0 ? qsTr("Ready on this PC: %1.").arg(pane.javaReady.join(", "))
                                                    : qsTr("Portal downloads Java the first time an instance needs it.")
                }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Download Java when none fits")
            description: Settings.javaAutomatic ? qsTr("Off, Portal only picks among the Java versions already on this PC, and a launch stops when none of them fits.")
                                                : qsTr("Only matters while Portal manages Java.")
            keywords: "java download automatic mojang runtime fetch"
            store: pane.more
            settingKey: "javaDownload"
            dim: !Settings.javaAutomatic
        }

        SettingsToggleRow {
            label: qsTr("Keep downloaded Java up to date")
            description: Settings.javaAutomatic ? qsTr("Before a game starts, the Java Portal downloaded for it is brought up to its latest build. Off, it stays as it was downloaded.")
                                                : qsTr("Only matters while Portal manages Java.")
            keywords: "java update automatic latest build patch security newer"
            store: pane.more
            settingKey: "javaUpdate"
            dim: !Settings.javaAutomatic || (pane.more !== null && !pane.more.javaDownload)
        }

        SettingsSelectRow {
            id: javaRow

            readonly property var chosen: Settings.javaInstalls.find(j => j.id === Settings.javaOverride) ?? null

            label: qsTr("Use this Java instead")
            answers: qsTr("java path; which java; change java; pick a java; java location")
            description: Settings.javaAutomatic ? qsTr("Turn off the switch above to pick one yourself.")
                       : qsTr("Every instance starts with the Java you pick here, whatever its Minecraft version.")
            keywords: "java path override custom javaw executable"
            store: Settings
            settingKey: "javaOverride"
            dim: Settings.javaAutomatic
            selectWidth: 210
            options: [{ value: "", label: qsTr("Not chosen") }].concat(Settings.javaInstalls.map(j => ({ value: j.id, label: [j.name, [j.vendor, j.version].filter(t => t.length > 0).join(" ")].filter(t => t.length > 0).join(", ") })))

            notes: [
                SettingsNote {
                    visible: !Settings.javaAutomatic && Settings.javaOverride.length === 0
                    tone: "warning"
                    text: qsTr("No Java is chosen, so instances cannot start. Pick one, or let Portal manage Java.")
                },
                Label {
                    visible: !Settings.javaAutomatic && javaRow.chosen !== null
                    width: parent.width
                    text: javaRow.chosen ? javaRow.chosen.path : ""
                    font.family: Theme.fontMono
                    font.pixelSize: 11
                    color: Theme.textDim
                    elide: Text.ElideMiddle
                }
            ]

            Button {
                objectName: "javaFind"
                iconName: "search"
                busy: pane.more !== null && pane.more.javaSearching
                tip: qsTr("Look for Java on this PC")
                onClicked: pane.more.findJava()
            }
            Button {
                text: qsTr("Browse")
                tip: qsTr("Point to a Java that is not in the list")
                onClicked: Settings.browseJava()
            }
        }

        // One particular Java, fetched by hand. Nothing is asked of the network
        // until the row is opened.
        SettingRow {
            id: getJavaRow
            objectName: "javaGetRow"

            property bool open: false
            readonly property string phase: open ? JavaGet.state : "idle"
            readonly property bool working: phase === "downloading"
            readonly property string wanted: open && JavaGet.build.length > 0 ? qsTr("%1, build %2").arg(pickedLabel).arg(JavaGet.build) : ""
            readonly property string pickedLabel: {
                if (!open)
                    return ""
                const one = JavaGet.majors.find(m => m.value === JavaGet.major)
                return one ? one.label : ""
            }

            label: qsTr("Get another Java")
            description: qsTr("Downloads one particular Java into Portal's own folder, for a pack that asks for a version or a maker Portal would not pick by itself.")
            keywords: "java download install get another temurin adoptium zulu azul jre jdk version specific manual"

            Button {
                objectName: "javaGetOpen"
                visible: !getJavaRow.open
                text: qsTr("Choose one")
                onClicked: {
                    getJavaRow.open = true
                    JavaGet.load()
                }
            }
            Button {
                objectName: "javaGetClose"
                visible: getJavaRow.open && !getJavaRow.working
                variant: "ghost"
                text: qsTr("Close")
                onClicked: {
                    JavaGet.acknowledge()
                    getJavaRow.open = false
                }
            }

            Connections {
                target: getJavaRow.open ? JavaGet : null
                function onInstalled(name) {
                    // The list above reads the Java folder again, so the new one can be picked.
                    if (pane.more)
                        pane.more.findJava()
                    Settings.changed()
                }
            }

            notes: [
                SettingsNote {
                    visible: getJavaRow.phase === "listing"
                    busy: true
                    text: qsTr("Reading what is available.")
                },
                SettingsNote {
                    visible: getJavaRow.phase === "failed"
                    tone: "danger"
                    text: getJavaRow.open ? JavaGet.error : ""
                    actionText: qsTr("Try again")
                    actionName: "javaGetRetry"
                    onTriggered: JavaGet.build.length > 0 ? JavaGet.download() : JavaGet.load()
                },
                SettingsNote {
                    visible: getJavaRow.phase === "done"
                    tone: "good"
                    text: qsTr("%1 is on this PC now. Pick it under \"Use this Java instead\", or in an instance's own settings.").arg(getJavaRow.wanted)
                },
                SettingsNote {
                    visible: getJavaRow.phase === "ready" && JavaGet.present
                    iconName: "check"
                    text: qsTr("%1 is already on this PC.").arg(getJavaRow.wanted)
                }
            ]

            below: Column {
                visible: getJavaRow.open
                width: parent ? parent.width : 0
                spacing: 10

                Flow {
                    width: parent.width
                    spacing: 8

                    Select {
                        id: vendorSelect
                        objectName: "javaGetVendor"
                        width: 180
                        enabled: !getJavaRow.working
                        model: getJavaRow.open ? JavaGet.vendors : []
                        textRole: "label"
                        currentIndex: getJavaRow.open ? JavaGet.vendors.findIndex(v => v.value === JavaGet.vendor) : -1
                        Accessible.name: qsTr("Who makes it")
                        onActivated: index => {
                            JavaGet.vendor = JavaGet.vendors[index].value
                            currentIndex = Qt.binding(() => getJavaRow.open ? JavaGet.vendors.findIndex(v => v.value === JavaGet.vendor) : -1)
                        }
                    }
                    Select {
                        id: majorSelect
                        objectName: "javaGetMajor"
                        width: 130
                        enabled: !getJavaRow.working && count > 0
                        model: getJavaRow.open ? JavaGet.majors : []
                        textRole: "label"
                        currentIndex: getJavaRow.open ? JavaGet.majors.findIndex(m => m.value === JavaGet.major) : -1
                        Accessible.name: qsTr("Java version")
                        onActivated: index => {
                            JavaGet.major = JavaGet.majors[index].value
                            currentIndex = Qt.binding(() => getJavaRow.open ? JavaGet.majors.findIndex(m => m.value === JavaGet.major) : -1)
                        }
                    }
                    Button {
                        objectName: "javaGetDownload"
                        visible: !getJavaRow.working
                        variant: "primary"
                        iconName: "download"
                        enabled: getJavaRow.phase === "ready" && !JavaGet.present
                        text: getJavaRow.wanted.length > 0 && getJavaRow.phase === "ready" ? qsTr("Download build %1").arg(JavaGet.build) : qsTr("Download")
                        onClicked: JavaGet.download()
                    }
                    Button {
                        objectName: "javaGetCancel"
                        visible: getJavaRow.working
                        text: qsTr("Stop")
                        onClicked: JavaGet.cancel()
                    }
                }

                Column {
                    visible: getJavaRow.working
                    width: Math.min(parent.width, 420)
                    spacing: 6

                    ProgressBar {
                        width: parent.width
                        indeterminate: getJavaRow.working && JavaGet.progress < 0
                        value: getJavaRow.working ? Math.max(0, JavaGet.progress) : 0
                    }
                    Label {
                        width: parent.width
                        text: getJavaRow.working ? (JavaGet.progress >= 0 ? qsTr("%1, %2%").arg(JavaGet.step).arg(Math.round(JavaGet.progress * 100)) : JavaGet.step) : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                }
            }
        }

        SettingRow {
            id: javaTestRow

            readonly property string phase: pane.more ? pane.more.javaTestState : "idle"

            label: qsTr("Test the chosen Java")
            description: qsTr("Starts the Java picked above with the memory and the arguments set here, and says whether it runs. Catches a mistyped argument before a launch does.")
            keywords: "java test check verify arguments works"
            advanced: true
            dim: Settings.javaOverride.length === 0

            Button {
                objectName: "javaTestButton"
                text: javaTestRow.phase === "idle" ? qsTr("Test") : qsTr("Test again")
                busy: javaTestRow.phase === "running"
                onClicked: pane.more.testJava(Settings.javaOverride)
            }

            notes: [
                SettingsNote {
                    visible: Settings.javaOverride.length === 0
                    text: qsTr("Pick a Java under \"Use this Java instead\" first. The Java versions Portal manages are tested when they are downloaded.")
                },
                SettingsNote {
                    visible: javaTestRow.phase !== "idle" && Settings.javaOverride.length > 0
                    busy: javaTestRow.phase === "running"
                    tone: javaTestRow.phase === "good" ? "good" : javaTestRow.phase === "bad" ? "danger" : "plain"
                    text: pane.more ? pane.more.javaTestText : ""
                }
            ]
        }

        SettingsTextRow {
            label: qsTr("Java arguments")
            description: qsTr("Extra options added to the command that starts the game, for every instance that has none of its own.")
            keywords: "jvm arguments flags args options xx garbage collector"
            store: pane.more
            settingKey: "javaArguments"
            fieldName: "javaArguments"
            wide: true
            mono: true
            hint: qsTr("Memory is set above, so leave -Xmx and -Xms out. One wrong option here stops every game from starting.")
        }

        SettingsToggleRow {
            label: qsTr("Steadier frames")
            description: pane.runtimeTunes ? qsTr("Runtime boost picks the garbage collector itself while it is on, so this waits.")
                                           : qsTr("Sets Java's garbage collector up for short pauses, so the game hitches less while it tidies memory.")
            keywords: "garbage collector gc g1 aikar flags stutter lag frames optimized"
            store: pane.more
            settingKey: "gcTuning"
            switchName: "gcTuningSwitch"
            dim: pane.runtimeTunes
        }

        SettingsChoiceRow {
            label: qsTr("Garbage collector")
            description: pane.more !== null && pane.more.gcPreset === "shenandoah" ? qsTr("Shenandoah keeps pauses shortest. It needs Java 11 or newer; older versions get G1 instead.")
                                                                                   : qsTr("G1 with settings tuned for Minecraft. Works on every Java version.")
            keywords: "garbage collector gc g1 shenandoah preset"
            store: pane.more
            settingKey: "gcPreset"
            dim: pane.runtimeTunes || (pane.more !== null && !pane.more.gcTuning)
            options: [
                { value: "g1", label: "G1" },
                { value: "shenandoah", label: "Shenandoah" }
            ]
        }

        SettingsToggleRow {
            label: qsTr("Skip the Java version check")
            description: qsTr("Lets a game start on a Java that its Minecraft version says it does not support. It usually crashes; some old modpacks need it.")
            keywords: "java compatibility check ignore incompatible version"
            store: pane.more
            settingKey: "skipJavaCheck"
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
    
        SettingsToggleRow {
            label: qsTr("Close the log window when the game ends")
            description: qsTr("Only after a clean exit. After a crash the window stays, so you can read what went wrong.")
            keywords: "console log window close automatically exit"
            store: pane.more
            settingKey: "consoleAutoClose"
        }

        SettingsSelectRow {
            label: qsTr("Log font")
            description: qsTr("The typeface of the game log window. Fonts with letters of one width keep its columns straight.")
            keywords: "console font typeface monospace log"
            store: pane.more
            settingKey: "consoleFont"
            selectWidth: 250
            searchable: true
            searchPlaceholder: qsTr("Search fonts")
            options: pane.more ? pane.more.fixedFonts.map(f => ({ value: f, label: f })) : []
        }

        SettingsNumberRow {
            label: qsTr("Log font size")
            description: qsTr("In points.")
            keywords: "console font size log text"
            store: pane.more
            settingKey: "consoleFontSize"
            from: 5
            to: 32
            unit: qsTr("pt")
        }

        SettingsNumberRow {
            label: qsTr("Lines the log keeps")
            description: qsTr("A long session can print millions of lines. Past this many, the rule below decides what happens.")
            keywords: "console log limit lines maximum history buffer"
            store: pane.more
            settingKey: "consoleMaxLines"
            from: 10000
            to: 1000000
            unit: qsTr("lines")
        }

        SettingsToggleRow {
            label: qsTr("Stop the log when it is full")
            description: pane.more !== null && pane.more.consoleStopOnOverflow ? qsTr("New lines are no longer shown once the limit is reached. The game's own log file still has them.")
                                                                               : qsTr("The oldest lines make room for new ones.")
            keywords: "console log overflow stop full limit"
            store: pane.more
            settingKey: "consoleStopOnOverflow"
        }
    }

    SettingsGroup {
        title: qsTr("Commands around a launch")
        caption: qsTr("Run for every instance that has none of its own. $INST_NAME, $INST_ID, $INST_DIR, $INST_MC_DIR, $INST_JAVA and $INST_JAVA_ARGS are filled in.")

        SettingsTextRow {
            label: qsTr("Before the instance is read")
            description: qsTr("Runs first of all, before Portal looks at the instance's files. For scripts that put those files in place.")
            keywords: "pre-load preload command script before"
            store: pane.more
            settingKey: "preLoadCommand"
            wide: true
            mono: true
        }

        SettingsTextRow {
            label: qsTr("Before the game starts")
            description: qsTr("Runs once everything is ready, just before Java. The launch stops if the command fails.")
            keywords: "pre-launch prelaunch command script before"
            store: pane.more
            settingKey: "preLaunchCommand"
            fieldName: "preLaunchCommand"
            wide: true
            mono: true
        }

        SettingsTextRow {
            label: qsTr("Wrapper")
            description: qsTr("A program that starts Java in Portal's place and is handed the whole command, such as a profiler or a sandbox.")
            keywords: "wrapper command prefix optirun gamemode profiler"
            store: pane.more
            settingKey: "wrapperCommand"
            wide: true
            mono: true
        }

        SettingsTextRow {
            label: qsTr("After the game closes")
            description: qsTr("Runs when Minecraft has exited, whether it closed cleanly or crashed.")
            keywords: "post-exit postexit command script after"
            store: pane.more
            settingKey: "postExitCommand"
            wide: true
            mono: true
        }
    }

    SettingsGroup {
        title: qsTr("Environment variables")

        SettingRow {
            label: qsTr("Variables set for the game")
            description: (Qt.platform.os === "windows" ? qsTr("Added on top of the ones Windows already has, for the game and for the commands above. An instance can keep a list of its own.") : qsTr("Added on top of the ones your system already has, for the game and for the commands above. An instance can keep a list of its own."))
            keywords: "environment variables env path java_home"
            store: pane.more
            settingKey: "environment"
            defaultText: qsTr("none")

            below: SettingsPairs {
                width: parent.width
                entries: pane.more ? pane.more.environment : []
                save: (name, value) => pane.more.setEnvironment(name, value)
                drop: name => pane.more.removeEnvironment(name)
            }
        }
    }

    SettingsGroup {
        title: qsTr("Compatibility")

        SettingsToggleRow {
            label: qsTr("Fix skins and sounds in very old versions")
            description: qsTr("Minecraft from before 1.6 asks servers that are long gone for skins, capes and sounds. This sends those requests somewhere that still answers.")
            keywords: "legacy online fixes old versions skins sounds beta alpha betacraft"
            store: pane.more
            settingKey: "onlineFixes"
        }

        SettingRow {
            id: glfwRow
            label: qsTr("Use the system's GLFW")
            description: qsTr("Swaps the windowing library the game ships for one installed on this PC. The path can stay empty to let the system find it.")
            keywords: "native glfw library workaround wayland"
            store: pane.more
            settingKeys: ["nativeGlfw", "glfwPath"]
            problemKey: "glfwPath"
            advanced: true
            toggle: glfwSwitch
            defaultText: qsTr("off")

            TextField {
                visible: glfwSwitch.checked
                width: 210
                font.family: Theme.fontMono
                font.pixelSize: 12
                text: pane.more ? pane.more.glfwPath : ""
                placeholderText: qsTr("Path to the library")
                Accessible.name: qsTr("Path to GLFW")
                onEditingFinished: {
                    pane.more.glfwPath = text
                    text = Qt.binding(() => pane.more ? pane.more.glfwPath : "")
                }
            }
            Switch {
                id: glfwSwitch
                checked: pane.more !== null && pane.more.nativeGlfw
                Accessible.name: glfwRow.label
                onToggled: {
                    pane.more.nativeGlfw = checked
                    checked = Qt.binding(() => pane.more !== null && pane.more.nativeGlfw)
                }
            }
        }

        SettingRow {
            id: openAlRow
            label: qsTr("Use the system's OpenAL")
            description: qsTr("The same for the sound library. Helps when the game has no sound with the one it ships.")
            keywords: "native openal library sound audio workaround"
            store: pane.more
            settingKeys: ["nativeOpenAl", "openAlPath"]
            problemKey: "openAlPath"
            advanced: true
            toggle: openAlSwitch
            defaultText: qsTr("off")

            TextField {
                visible: openAlSwitch.checked
                width: 210
                font.family: Theme.fontMono
                font.pixelSize: 12
                text: pane.more ? pane.more.openAlPath : ""
                placeholderText: qsTr("Path to the library")
                Accessible.name: qsTr("Path to OpenAL")
                onEditingFinished: {
                    pane.more.openAlPath = text
                    text = Qt.binding(() => pane.more ? pane.more.openAlPath : "")
                }
            }
            Switch {
                id: openAlSwitch
                checked: pane.more !== null && pane.more.nativeOpenAl
                Accessible.name: openAlRow.label
                onToggled: {
                    pane.more.nativeOpenAl = checked
                    checked = Qt.binding(() => pane.more !== null && pane.more.nativeOpenAl)
                }
            }
        }

        SettingRow {
            id: sdlRow
            label: qsTr("Use the system's SDL")
            description: qsTr("The same for the input library the newest Minecraft versions use.")
            keywords: "native sdl library input controller workaround"
            store: pane.more
            settingKeys: ["nativeSdl", "sdlPath"]
            problemKey: "sdlPath"
            advanced: true
            toggle: sdlSwitch
            defaultText: qsTr("off")

            TextField {
                visible: sdlSwitch.checked
                width: 210
                font.family: Theme.fontMono
                font.pixelSize: 12
                text: pane.more ? pane.more.sdlPath : ""
                placeholderText: qsTr("Path to the library")
                Accessible.name: qsTr("Path to SDL")
                onEditingFinished: {
                    pane.more.sdlPath = text
                    text = Qt.binding(() => pane.more ? pane.more.sdlPath : "")
                }
            }
            Switch {
                id: sdlSwitch
                checked: pane.more !== null && pane.more.nativeSdl
                Accessible.name: sdlRow.label
                onToggled: {
                    pane.more.nativeSdl = checked
                    checked = Qt.binding(() => pane.more !== null && pane.more.nativeSdl)
                }
            }
        }

        // Linux only; the launcher has nothing behind these four anywhere else.
        SettingsToggleRow {
            label: qsTr("Feral GameMode")
            description: Settings.has.gameMode === false ? qsTr("GameMode is not on this system, or Portal cannot reach it from here, so this does nothing yet.")
                       : qsTr("Asks the system to favour the game while it runs.")
            dim: Settings.has.gameMode === false
            keywords: "gamemode feral linux performance"
            present: Qt.platform.os === "linux"
            store: pane.more
            settingKey: "gameMode"
        }

        SettingsToggleRow {
            label: qsTr("MangoHud")
            description: Settings.has.mangoHud === false ? qsTr("MangoHud is not installed, so this does nothing yet. Install it with your system's package manager and open Portal again.")
                       : qsTr("Draws frame rate and temperatures over the game.")
            dim: Settings.has.mangoHud === false
            keywords: "mangohud overlay fps linux"
            present: Qt.platform.os === "linux"
            store: pane.more
            settingKey: "mangoHud"
        }

        SettingsToggleRow {
            label: qsTr("Run on the dedicated graphics card")
            description: qsTr("For laptops with two graphics chips.")
            keywords: "discrete gpu graphics card prime linux"
            present: Qt.platform.os === "linux"
            store: pane.more
            settingKey: "discreteGpu"
        }

        SettingsToggleRow {
            label: qsTr("Zink")
            description: qsTr("Runs the game's OpenGL on top of Vulkan.")
            keywords: "zink vulkan opengl mesa linux"
            present: Qt.platform.os === "linux"
            store: pane.more
            settingKey: "zink"
        }
    }
}
