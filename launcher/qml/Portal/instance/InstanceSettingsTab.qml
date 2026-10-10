import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// Settings for this instance. Every control applies as you change it.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var prefs: host.detail.settings
    readonly property real scrollY: flick.contentY - flick.originY + flick.topMargin
    readonly property real column: Math.min(host.usable, 780)

    // The advanced rows stay folded away until someone asks for them.
    property bool advancedOpen: false

    function lab(c) {
        if (c.what === "end")
            flick.contentY = flick.originY + flick.contentHeight - flick.height + flick.bottomMargin
        else if (c.what === "at")
            flick.contentY = flick.originY - flick.topMargin + c.y
        else if (c.what === "advanced")
            advancedOpen = c.on !== false
        else if (c.what === "env")
            prefs.setEnvironment(c.name, c.value)
        else if (c.what === "jvmArgs")
            prefs.jvmArgs = c.value
    }

    function megabytes(mb) {
        return mb >= 1024 ? gigabytes(mb) : qsTr("%1 MB").arg(mb)
    }

    function focusName() {
        flick.contentY = flick.originY - flick.topMargin
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    // Settings sync is one thing for the whole launcher; this page only says whether
    // this instance is in it, and shows what it shares.
    readonly property bool syncMember: host.detail.has("sync") && SettingsSync.enabled && inst !== null && SettingsSync.isMember(inst.instanceId)

    function setSyncMember(on) {
        if (SettingsSync.scope === "all") {
            if (on)
                return
            SettingsSync.setScope("chosen")
        }
        SettingsSync.setMember(inst.instanceId, on)
    }

    function gigabytes(mb) {
        const g = mb / 1024
        return qsTr("%1 GB").arg(g === Math.round(g) ? g : g.toFixed(1))
    }

    component Group: Column {
        id: group

        property string title
        property string note: ""
        default property alias rows: inner.data

        width: parent.width
        spacing: 10

        Column {
            x: 2
            width: parent.width - 4
            spacing: 4

            Label {
                text: group.title
                role: "title"
            }
            Label {
                visible: group.note.length > 0
                width: parent.width
                text: group.note
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
        }
        Panel {
            width: parent.width
            height: inner.height

            Column {
                id: inner
                width: parent.width
            }
        }
    }

    Flickable {
        id: flick
        objectName: "settingsScroll"
        anchors.fill: parent
        topMargin: tab.host.fullInset + 22
        bottomMargin: 36
        contentWidth: width
        contentHeight: groups.height
        boundsBehavior: Flickable.StopAtBounds

        // A flickable does not start at its top margin by itself.
        property real lastTop: topMargin
        onTopMarginChanged: {
            contentY -= topMargin - lastTop
            lastTop = topMargin
        }
        Component.onCompleted: contentY = originY - topMargin

        SmoothWheel {
            flickable: flick
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + 3
        }

        Column {
            id: groups
            x: tab.host.gutter
            width: tab.column
            spacing: 28

            Label {
                visible: tab.inst !== null && (tab.inst.running || tab.inst.launching)
                width: parent.width
                text: qsTr("The game is open. Changes here take effect the next time you launch.")
                color: Theme.warning
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }

            Group {
                title: qsTr("Minecraft and loader")
                note: qsTr("Choose the Minecraft version, change the loader build, or replace the loader. Your mods and worlds stay in this instance; make sure they support your chosen version.")

                InstanceSettingRow {
                    divider: false
                    title: tab.inst ? qsTr("Minecraft %1").arg(tab.inst.mcVersion) : qsTr("Minecraft")
                    detail: tab.inst ? tab.inst.loader + (tab.inst.loaderVersion.length ? " " + tab.inst.loaderVersion : "") : ""
                    Button {
                        objectName: "changeInstanceVersions"
                        text: qsTr("Change versions")
                        enabled: tab.inst !== null && !tab.inst.running && !tab.inst.launching
                        onClicked: versionsDialog.open()
                    }
                }
            }

            Group {
                title: qsTr("General")

                InstanceSettingRow {
                    divider: false
                    title: qsTr("Name")

                    TextField {
                        id: nameField
                        objectName: "settingsName"
                        width: Math.min(320, tab.column * 0.5)
                        text: tab.inst ? tab.inst.name : ""
                        invalid: text.trim().length === 0
                        onTextEdited: {
                            if (text.trim().length > 0)
                                tab.inst.name = text
                        }
                        Accessible.name: qsTr("Name")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Minecraft and loader")
                    detail: {
                        if (!tab.inst)
                            return ""
                        const loader = tab.inst.loader.length > 0 && tab.inst.loader !== "Vanilla" ? tab.inst.loader + (tab.host.detail.loaderVersion.length > 0 ? " " + tab.host.detail.loaderVersion : "") : qsTr("no mod loader")
                        return qsTr("Minecraft %1, %2.").arg(tab.inst.mcVersion).arg(loader)
                    }

                    Button {
                        objectName: "changeGame"
                        text: qsTr("Change")
                        busy: tab.host.detail.game.busy
                        onClicked: tab.host.changeGame("")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Group")
                    detail: qsTr("Where it sits in your library.")

                    Select {
                        id: groupSelect
                        readonly property var names: [""].concat(Library.groups.filter(g => g.name.length > 0).map(g => g.name))
                        width: 220
                        model: names.map(n => n.length > 0 ? n : qsTr("No group"))
                        currentIndex: Math.max(0, names.indexOf(tab.inst ? tab.inst.group : ""))
                        onActivated: index => Library.setGroup(tab.inst, names[index])
                        Accessible.name: qsTr("Group")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Icon and cover")
                    detail: qsTr("Any screenshot can be the cover: open it and choose Use as cover.")

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40
                        height: 40
                        radius: 9
                        color: Theme.sunken

                        Image {
                            anchors.fill: parent
                            anchors.margins: 5
                            source: tab.inst ? tab.inst.icon : ""
                            sourceSize: Qt.size(64, 64)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                    }
                    Cover {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 71
                        height: 40
                        radius: 7
                        source: tab.inst ? tab.inst.cover : ""
                        pixelated: tab.inst !== null && String(tab.inst.cover).indexOf("/art/raw/") < 0
                        decodeSize: Qt.size(384, 216)
                    }
                    Button {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Change")
                        onClicked: tab.host.personalize()
                    }
                }
            }

            Group {
                title: qsTr("Java and memory")

                InstanceSettingRow {
                    id: memoryRow
                    divider: false
                    stacked: true
                    title: qsTr("Memory")
                    detail: qsTr("How much RAM Minecraft may use. More is not always better: past what the pack needs, Java only spends longer tidying up.")
                    overridden: tab.prefs.memoryMb !== tab.prefs.memoryDefaultMb
                    onResetRequested: tab.prefs.memoryMb = tab.prefs.memoryDefaultMb

                    Item {
                        width: memoryRow.slotWidth
                        height: 62

                        readonly property real recommendedX: memory.leftPadding + 8 + (tab.prefs.memoryRecommendedMb - memory.from) / (memory.to - memory.from) * (memory.availableWidth - 16)

                        Slider {
                            id: memory
                            objectName: "memorySlider"
                            width: parent.width - 96
                            from: tab.prefs.memoryFloorMb
                            to: tab.prefs.memoryCeilingMb
                            stepSize: 512
                            snapMode: T.Slider.SnapAlways
                            value: tab.prefs.memoryMb
                            onMoved: {
                                tab.prefs.memoryMb = value
                                value = Qt.binding(() => tab.prefs.memoryMb)
                            }
                            Accessible.name: qsTr("Memory")
                        }
                        Label {
                            anchors.right: parent.right
                            anchors.verticalCenter: memory.verticalCenter
                            text: tab.gigabytes(tab.prefs.memoryMb)
                            role: "heading"
                            tabular: true
                        }
                        Rectangle {
                            x: parent.recommendedX - 1
                            y: 22
                            width: 2
                            height: 7
                            radius: 1
                            color: Theme.textDim
                        }
                        Button {
                            objectName: "memoryRecommended"
                            x: Math.max(0, Math.min(memory.width - width, parent.recommendedX - width / 2))
                            y: 32
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Recommended %1").arg(tab.gigabytes(tab.prefs.memoryRecommendedMb))
                            tip: tab.inst ? qsTr("About right for %1 mods on a PC with %2").arg(InstanceWords.count(tab.inst.modCount)).arg(tab.gigabytes(tab.prefs.systemMemoryMb)) : ""
                            onClicked: tab.prefs.memoryMb = tab.prefs.memoryRecommendedMb
                        }
                        Label {
                            visible: tab.prefs.memoryMb > tab.prefs.systemMemoryMb * 0.75
                            anchors.right: parent.right
                            y: 38
                            text: qsTr("Leaves only %1 for everything else").arg(tab.gigabytes(tab.prefs.systemMemoryMb - tab.prefs.memoryMb))
                            role: "small"
                            color: Theme.warning
                        }
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Java")
                    detail: tab.prefs.javaManaged ? qsTr("%1, managed automatically. Portal picks the right Java for this version of Minecraft and keeps it up to date.").arg(tab.prefs.javaManagedVersion)
                                                  : qsTr("Using a Java you chose. Portal will not update or replace it.")

                    Select {
                        visible: !tab.prefs.javaManaged
                        width: 230
                        model: tab.prefs.javaInstalls.map(j => j.label)
                        currentIndex: Math.max(0, tab.prefs.javaInstalls.findIndex(j => j.path === tab.prefs.javaPath))
                        onActivated: index => tab.prefs.javaPath = tab.prefs.javaInstalls[index].path
                        Accessible.name: qsTr("Java installation")
                    }
                    Button {
                        objectName: "javaOverride"
                        variant: tab.prefs.javaManaged ? "secondary" : "ghost"
                        text: tab.prefs.javaManaged ? qsTr("Use my own") : qsTr("Back to automatic")
                        onClicked: {
                            tab.prefs.javaManaged = !tab.prefs.javaManaged
                            if (!tab.prefs.javaManaged && tab.prefs.javaPath.length === 0 && tab.prefs.javaInstalls.length > 0)
                                tab.prefs.javaPath = tab.prefs.javaInstalls[0].path
                        }
                    }
                }
            }

            Group {
                title: qsTr("Game window")

                InstanceSettingRow {
                    divider: false
                    title: tab.host.detail.has("maximized") ? qsTr("Open the game maximized") : qsTr("Start in fullscreen")
                    detail: tab.host.detail.has("maximized") ? qsTr("The window fills the screen. Minecraft's own fullscreen is set in the game.") : ""

                    Switch {

                        quiet: true
                        checked: tab.prefs.fullscreen
                        onToggled: {
                            tab.prefs.fullscreen = checked
                            checked = Qt.binding(() => tab.prefs.fullscreen)
                        }
                        Accessible.name: qsTr("Start in fullscreen")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Window size")
                    detail: qsTr("Width and height in pixels when the game opens.")
                    dimmed: tab.prefs.fullscreen

                    TextField {
                        objectName: "settingsWidth"
                        width: 76
                        horizontalAlignment: TextInput.AlignHCenter
                        text: tab.prefs.windowWidth
                        validator: IntValidator { bottom: 320; top: 7680 }
                        onEditingFinished: tab.prefs.windowWidth = parseInt(text)
                        Accessible.name: qsTr("Window width")
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "x"
                        color: Theme.textDim
                    }
                    TextField {
                        width: 76
                        horizontalAlignment: TextInput.AlignHCenter
                        text: tab.prefs.windowHeight
                        validator: IntValidator { bottom: 240; top: 4320 }
                        onEditingFinished: tab.prefs.windowHeight = parseInt(text)
                        Accessible.name: qsTr("Window height")
                    }
                }
            }

            Group {
                visible: tab.host.detail.has("gc") || tab.host.detail.has("boost")
                title: qsTr("Performance")

                InstanceSettingRow {
                    visible: tab.host.detail.has("boost")
                    height: visible ? implicitHeight : 0
                    divider: false
                    title: qsTr("Runtime boost")
                    detail: qsTr("Portal Runtime tunes how Java and the game's process run this instance, and times each launch. Turn it off to rule it out when a mod misbehaves.")

                    Switch {

                        quiet: true
                        objectName: "settingsBoost"
                        checked: tab.prefs.boost
                        onToggled: {
                            tab.prefs.boost = checked
                            checked = Qt.binding(() => tab.prefs.boost)
                        }
                        Accessible.name: qsTr("Runtime boost")
                    }
                }
                InstanceSettingRow {
                    visible: tab.host.detail.has("boostStartup")
                    height: visible ? implicitHeight : 0
                    title: qsTr("Faster startup")
                    detail: qsTr("Keeps a cache of loaded classes between launches.")
                    dimmed: !tab.prefs.boost

                    Switch {

                        quiet: true
                        checked: tab.prefs.boostStartup
                        onToggled: {
                            tab.prefs.boostStartup = checked
                            checked = Qt.binding(() => tab.prefs.boostStartup)
                        }
                        Accessible.name: qsTr("Faster startup")
                    }
                }
                InstanceSettingRow {
                    visible: tab.host.detail.has("gc")
                    height: visible ? implicitHeight : 0
                    divider: tab.host.detail.has("boost")
                    title: qsTr("Steadier frames")
                    detail: tab.prefs.boost ? qsTr("The boost picks the garbage collector itself while it is on.")
                                            : qsTr("A garbage collector set up for short pauses instead of raw throughput.")
                    // Portal Runtime's Java arguments take the place of this preset.
                    dimmed: tab.host.detail.has("boost") && tab.prefs.boost

                    Switch {

                        quiet: true
                        checked: tab.prefs.boostFrames
                        onToggled: {
                            tab.prefs.boostFrames = checked
                            checked = Qt.binding(() => tab.prefs.boostFrames)
                        }
                        Accessible.name: qsTr("Steadier frames")
                    }
                }
                InstanceSettingRow {
                    visible: tab.host.detail.has("boostMemory")
                    height: visible ? implicitHeight : 0
                    title: qsTr("Give memory back")
                    detail: qsTr("Hands unused memory back to Windows while you play. Helps when RAM is tight.")
                    dimmed: !tab.prefs.boost

                    Switch {

                        quiet: true
                        checked: tab.prefs.boostMemory
                        onToggled: {
                            tab.prefs.boostMemory = checked
                            checked = Qt.binding(() => tab.prefs.boostMemory)
                        }
                        Accessible.name: qsTr("Give memory back")
                    }
                }
            }

            Group {
                title: qsTr("Before and after launch")
                note: qsTr("Commands run in the instance folder. $INST_NAME, $INST_DIR and $INST_MC_DIR are filled in for you.")

                InstanceSettingRow {
                    divider: false
                    title: qsTr("Before launch")

                    TextField {
                        width: Math.min(340, tab.column * 0.5)
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        text: tab.prefs.preLaunchCommand
                        placeholderText: qsTr("None")
                        onTextEdited: tab.prefs.preLaunchCommand = text
                        Accessible.name: qsTr("Command before launch")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Wrapper")
                    detail: qsTr("A program that starts Java instead of Portal, such as a profiler.")

                    TextField {
                        width: Math.min(340, tab.column * 0.5)
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        text: tab.prefs.wrapperCommand
                        placeholderText: qsTr("None")
                        onTextEdited: tab.prefs.wrapperCommand = text
                        Accessible.name: qsTr("Wrapper command")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("After the game closes")

                    TextField {
                        width: Math.min(340, tab.column * 0.5)
                        font.family: Theme.fontMono
                        font.pixelSize: 12
                        text: tab.prefs.postExitCommand
                        placeholderText: qsTr("None")
                        onTextEdited: tab.prefs.postExitCommand = text
                        Accessible.name: qsTr("Command after exit")
                    }
                }
            }

            Group {
                title: qsTr("World backups")

                InstanceSettingRow {
                    divider: false
                    title: qsTr("Back up worlds before each launch")
                    detail: qsTr("Only worlds that changed since the last backup are copied. Restore one from the Worlds tab.")

                    Switch {

                        quiet: true
                        objectName: "settingsBackup"
                        checked: tab.prefs.backupOnLaunch
                        onToggled: {
                            tab.prefs.backupOnLaunch = checked
                            checked = Qt.binding(() => tab.prefs.backupOnLaunch)
                        }
                        Accessible.name: qsTr("Back up worlds before each launch")
                    }
                }
                InstanceSettingRow {
                    title: qsTr("Backups to keep")
                    detail: qsTr("Per world. Older ones are deleted, except those you made yourself.")
                    dimmed: !tab.prefs.backupOnLaunch

                    Select {
                        readonly property var choices: [3, 5, 10, 20]
                        width: 110
                        model: choices.map(n => String(n))
                        currentIndex: Math.max(0, choices.indexOf(tab.prefs.backupKeep))
                        onActivated: index => tab.prefs.backupKeep = choices[index]
                        Accessible.name: qsTr("Backups to keep")
                    }
                }
            }

            Loader {
                width: parent.width
                active: tab.host.detail.has("sync")
                sourceComponent: syncGroup
            }

            Component {
                id: syncGroup

                Group {
                    title: qsTr("Sync")
                    note: qsTr("Settings sync keeps the game's own settings the same across your instances. Which kinds are shared is chosen once in Settings. Here you can leave this instance out of one.")

                    InstanceSettingRow {
                        divider: false
                        title: qsTr("Take part in settings sync")
                        detail: !SettingsSync.enabled ? qsTr("Settings sync is switched off.")
                              : tab.syncMember ? qsTr("Changes made in the game reach the other instances, and theirs reach this one.")
                              : qsTr("This instance keeps its own settings. The others keep syncing without it.")

                        Button {
                            objectName: "openSyncSettings"
                            visible: !SettingsSync.enabled
                            text: qsTr("Open Settings")
                            onClicked: tab.host.navigate("settings", { section: "sync" })
                        }
                        Switch {
                            objectName: "syncMember"
                            quiet: true
                            visible: SettingsSync.enabled
                            checked: tab.syncMember
                            onToggled: {
                                tab.setSyncMember(checked)
                                checked = Qt.binding(() => tab.syncMember)
                            }
                            Accessible.name: qsTr("Take part in settings sync")
                        }
                    }

                    Repeater {
                        model: SettingsSync.categories

                        InstanceSettingRow {
                            id: kind

                            required property var modelData

                            readonly property bool shared: SettingsSync.isOn(modelData.key)

                            title: modelData.title
                            detail: shared ? modelData.detail : qsTr("Off for every instance. Turn it on in Settings to use it here.")
                            dimmed: !tab.syncMember || !shared

                            Switch {
                                objectName: "syncKind-" + kind.modelData.key
                                quiet: true
                                checked: kind.shared && tab.prefs.syncOptOut[kind.modelData.key] !== true
                                onToggled: {
                                    tab.prefs.setSyncOptOut(kind.modelData.key, !checked)
                                    checked = Qt.binding(() => kind.shared && tab.prefs.syncOptOut[kind.modelData.key] !== true)
                                }
                                Accessible.name: kind.modelData.title
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: 40

                Button {
                    id: advanced
                    objectName: "advancedSettings"
                    variant: "ghost"
                    iconName: "sliders-horizontal"
                    trailingIconName: tab.advancedOpen ? "chevron-up" : "chevron-down"
                    text: qsTr("Advanced settings")
                    onClicked: tab.advancedOpen = !tab.advancedOpen
                    Accessible.name: tab.advancedOpen ? qsTr("Hide the advanced settings") : qsTr("Show the advanced settings")
                }
                Label {
                    visible: !tab.advancedOpen
                    anchors.left: advanced.right
                    anchors.leftMargin: 12
                    anchors.right: parent.right
                    anchors.verticalCenter: advanced.verticalCenter
                    text: qsTr("Java arguments, starting memory and environment variables.")
                    role: "small"
                    color: Theme.textDim
                }
            }

            Loader {
                width: parent.width
                active: tab.advancedOpen
                sourceComponent: advancedGroup
            }

            Component {
                id: advancedGroup

                Group {
                    title: qsTr("Advanced")
                    note: qsTr("For when a pack's instructions tell you to. Wrong values here are the usual reason a game will not start.")

                    InstanceSettingRow {
                        id: argsRow
                        divider: false
                        stacked: true
                        title: qsTr("Java arguments")
                        detail: qsTr("Added to the command that starts the game. Memory is set above, so leave -Xmx and -Xms out.")
                        overridden: tab.prefs.jvmArgs !== tab.prefs.jvmArgsDefault
                        onResetRequested: tab.prefs.jvmArgs = tab.prefs.jvmArgsDefault

                        TextField {
                            objectName: "jvmArgs"
                            width: argsRow.slotWidth
                            font.family: Theme.fontMono
                            font.pixelSize: 12
                            text: tab.prefs.jvmArgs
                            placeholderText: qsTr("None")
                            onEditingFinished: tab.prefs.jvmArgs = text
                            Accessible.name: qsTr("Java arguments")
                        }
                    }
                    InstanceSettingRow {
                        title: qsTr("Memory to start with")
                        detail: qsTr("What Java takes at launch, before it grows to the amount set under Memory.")

                        Select {
                            readonly property var choices: [256, 512, 1024, 2048, 4096, 8192].filter(mb => mb <= tab.prefs.memoryMb)
                            readonly property var shown: choices.indexOf(tab.prefs.minMemoryMb) >= 0 ? choices : choices.concat([tab.prefs.minMemoryMb]).sort((a, b) => a - b)
                            width: 130
                            model: shown.map(mb => tab.megabytes(mb))
                            currentIndex: Math.max(0, shown.indexOf(tab.prefs.minMemoryMb))
                            onActivated: index => tab.prefs.minMemoryMb = shown[index]
                            Accessible.name: qsTr("Memory to start with")
                        }
                    }
                    InstanceSettingRow {
                        title: qsTr("Skip the Java version check")
                        detail: qsTr("Lets the game start on a Java that Minecraft says it does not support.")

                        Switch {
                            quiet: true
                            checked: tab.prefs.skipJavaCheck
                            onToggled: {
                                tab.prefs.skipJavaCheck = checked
                                checked = Qt.binding(() => tab.prefs.skipJavaCheck)
                            }
                            Accessible.name: qsTr("Skip the Java version check")
                        }
                    }
                    InstanceSettingRow {
                        id: envRow
                        stacked: true
                        title: qsTr("Environment variables")
                        detail: qsTr("Set for the game and for the commands above, on top of the ones Windows already has.")

                        Column {
                            width: envRow.slotWidth
                            spacing: 6

                            Repeater {
                                model: tab.prefs.environment

                                Item {
                                    id: variable

                                    required property var modelData

                                    width: parent.width
                                    height: 32

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: Theme.radius
                                        color: Theme.raised
                                    }
                                    Label {
                                        x: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 54
                                        text: variable.modelData.name + " = " + variable.modelData.value
                                        font.family: Theme.fontMono
                                        font.pixelSize: 12
                                    }
                                    IconButton {
                                        anchors.right: parent.right
                                        anchors.rightMargin: 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        extent: 28
                                        iconSize: 14
                                        iconName: "x"
                                        tip: qsTr("Remove %1").arg(variable.modelData.name)
                                        onClicked: tab.prefs.removeEnvironment(variable.modelData.name)
                                    }
                                }
                            }

                            Row {
                                width: parent.width
                                spacing: 8

                                function add() {
                                    const problem = tab.prefs.setEnvironment(envName.text, envValue.text)
                                    envProblem.text = problem
                                    if (problem.length > 0)
                                        return
                                    envName.clear()
                                    envValue.clear()
                                    envName.forceActiveFocus()
                                }

                                TextField {
                                    id: envName
                                    objectName: "envName"
                                    width: Math.round((parent.width - addEnv.width - 16) * 0.4)
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    placeholderText: qsTr("NAME")
                                    onAccepted: envValue.forceActiveFocus()
                                    Accessible.name: qsTr("Variable name")
                                }
                                TextField {
                                    id: envValue
                                    objectName: "envValue"
                                    width: parent.width - envName.width - addEnv.width - 16
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                    placeholderText: qsTr("value")
                                    onAccepted: parent.add()
                                    Accessible.name: qsTr("Variable value")
                                }
                                Button {
                                    id: addEnv
                                    objectName: "envAdd"
                                    iconName: "plus"
                                    text: qsTr("Add")
                                    enabled: envName.text.trim().length > 0
                                    onClicked: parent.add()
                                }
                            }
                            Label {
                                id: envProblem
                                visible: text.length > 0
                                width: parent.width
                                role: "small"
                                color: Theme.danger
                            }
                        }
                    }
                }
            }
        }
    }
    Dialog {
        id: versionsDialog
        objectName: "instanceVersionsDialog"
        title: qsTr("Minecraft and loader")
        subtitle: qsTr("Changing versions can make existing mods or worlds incompatible. Back up important worlds first.")
        width: Math.min(580, parent.width - 48)
        property string game: ""
        property string loader: "Vanilla"
        property string build: ""
        property string error: ""
        readonly property var games: Catalog.versions.map(v => v.id)
        readonly property var choices: {
            const loading = Catalog.loading
            return Catalog.loadersFor(game).filter(l => l.available).map(l => l.loader)
        }
        readonly property var builds: {
            const loading = Catalog.loading
            return Catalog.loaderVersions(loader, game)
        }
        onAboutToShow: {
            game = tab.inst.mcVersion
            loader = tab.inst.loader
            build = tab.inst.loaderVersion
            error = ""
        }
        Column {
            width: parent.width
            spacing: 12
            Label { text: qsTr("Minecraft version") }
            Select {
                objectName: "instanceMinecraftVersion"
                searchable: true
                width: parent.width
                model: versionsDialog.games
                currentIndex: versionsDialog.games.indexOf(versionsDialog.game)
                onActivated: index => {
                    versionsDialog.game = versionsDialog.games[index]
                    versionsDialog.build = ""
                }
            }
            Label { text: qsTr("Loader") }
            Select {
                objectName: "instanceLoader"
                width: parent.width
                model: versionsDialog.choices
                currentIndex: versionsDialog.choices.indexOf(versionsDialog.loader)
                onActivated: index => {
                    versionsDialog.loader = versionsDialog.choices[index]
                    versionsDialog.build = ""
                }
            }
            Label { text: qsTr("Loader version"); visible: versionsDialog.loader !== "Vanilla" }
            Select {
                objectName: "instanceLoaderVersion"
                searchable: true
                visible: versionsDialog.loader !== "Vanilla"
                width: parent.width
                model: versionsDialog.builds
                currentIndex: versionsDialog.builds.indexOf(versionsDialog.build)
                onActivated: index => versionsDialog.build = versionsDialog.builds[index]
            }
            Label {
                width: parent.width
                visible: Catalog.loading || Catalog.error.length > 0 || versionsDialog.error.length > 0
                text: versionsDialog.error || Catalog.error || qsTr("Loading versions...")
                color: Theme.warning
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Button {
                visible: Catalog.error.length > 0
                text: qsTr("Retry")
                onClicked: Catalog.reload()
            }
        }
        actions: [
            Button {
                text: qsTr("Cancel")
                variant: "ghost"
                onClicked: versionsDialog.close()
            },
            Button {
                objectName: "applyInstanceVersions"
                text: qsTr("Apply")
                enabled: !Catalog.loading && versionsDialog.games.includes(versionsDialog.game)
                         && versionsDialog.choices.includes(versionsDialog.loader)
                         && (versionsDialog.loader === "Vanilla" || versionsDialog.builds.includes(versionsDialog.build))
                onClicked: {
                    versionsDialog.error = tab.prefs.changeVersions(versionsDialog.game, versionsDialog.loader, versionsDialog.build)
                    if (versionsDialog.error.length === 0)
                        versionsDialog.close()
                }
            }
        ]
    }

}
