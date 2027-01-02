import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../friends"
import "../discover/reviews"
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// The instance at a glance, in the order a player needs it: whether it can be played, what is in
// the way or waiting, the world and the pictures they come back for, and the plain facts beside.
// Anything with nothing to say takes a line, or is not there at all.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance

    Loader {
        id: testAdd
        active: false
        sourceComponent: TestAddDialog {}
    }

    readonly property var detail: host.detail
    // Set by the page: rows come once the tab is finished, and leave before it does (see InstancePage).
    property bool built: false
    readonly property real scrollY: flick.contentY - flick.originY + flick.topMargin

    readonly property int gap: 40
    readonly property int columnGap: 48
    readonly property bool wide: host.usable >= 780
    readonly property real mainWidth: wide ? Math.round((host.usable - columnGap) * 0.62) : host.usable
    readonly property real sideWidth: wide ? host.usable - columnGap - mainWidth : host.usable

    // Kept by the backend: asking the whole list of files for these would walk a thousand rows.
    readonly property var pendingUpdates: detail.content.updatable
    readonly property int heldUpdates: detail.content.heldCount

    // Read once for the whole tab: every read of the list copies all of it, and there can be thousands.
    readonly property var shotList: detail.screenshots.all
    readonly property int shotCount: shotList.length

    // After a crash: the last set that closed the game cleanly, and what going back would change.
    readonly property var lastGood: detail.health.lastGood
    readonly property var goodDiff: detail.health.lastGoodDiff
    // It runs for somebody else: what is different there says more than any log.
    readonly property var playsToo: detail.health.crash !== null && inst !== null && HelpDesk.revision >= 0 ? HelpDesk.playsToo(inst.instanceId) : ({})
    readonly property string askText: !playsToo.name ? qsTr("Ask a friend")
                                      : playsToo.same ? qsTr("Compare with %1, who plays this version").arg(playsToo.name) : qsTr("Compare with %1, who plays this pack").arg(playsToo.name)
    // Whoever made the pack, when they can be told; and what friends told about a pack of one's own.
    readonly property var packOwner: detail.health.crash !== null && inst !== null && HelpDesk.revision >= 0 ? HelpDesk.owner(inst.instanceId) : ({})
    readonly property var toldCrashes: inst !== null && sharing.role === "owner" && HelpDesk.revision >= 0 ? HelpDesk.crashesOf(inst.instanceId) : []
    // What the launcher can do about the crash, best first. The first is the one the row offers.
    readonly property var crashWays: detail.health.crashActions
    readonly property string crashWay: crashWays.length > 0 ? crashWays[0].key : ""

    // Until the files have been read and looked over once, nothing is said about problems either way.
    readonly property bool healthKnown: detail.ready.health === true && !detail.content.loading && detail.health.lastChecked > 0
    readonly property var problems: healthKnown ? detail.health.problems : []
    // Without its component list nothing else about the instance means much, so that one leads.
    readonly property var packProblems: problems.filter(p => p.kind === "pack")
    readonly property var otherProblems: problems.filter(p => p.kind !== "pack")

    // The pack this instance was made from, as its site describes it; empty for any other instance.
    readonly property var pack: inst ? inst.pack : ({})
    readonly property bool fromPack: pack.project !== undefined && String(pack.project).length > 0

    readonly property LaunchState launch: LaunchState {
        instance: tab.inst
    }
    // The game has the files open: the backend refuses changes to mods until it closes.
    readonly property bool gameOpen: inst !== null && (inst.running || inst.launching)
    readonly property bool fetching: inst !== null && inst.fetching === true
    // Play cannot start until somebody signs in; the banner's button says so, this says why.
    readonly property bool signInNeeded: launch.blocked && (launch.fix === "signIn" || launch.fix === "signInAgain")

    readonly property var sharing: detail.sharing
    readonly property bool sharePush: sharing.shared && sharing.role === "owner" && sharing.pendingChanges > 0 && !sharing.busy
    readonly property bool sharePull: sharing.shared && sharing.role === "member" && sharing.updateAvailable && !sharing.busy

    // Where the updates backend stands for this instance, the same as the Content tab says it.
    readonly property var look: {
        const r = Updates.revision
        return inst ? Updates.stateFor(inst.instanceId) : ({})
    }
    // Vanilla, or nothing added yet: there is nothing to look for updates of.
    readonly property bool hasMods: detail.has("updates") && detail.content.count > 0

    // Which test version of a shared pack this instance is, if it is one: what it is called, and what is new in it.
    readonly property var test: inst && Crew.revision >= 0 ? Crew.testOf(inst.instanceId) : ({})
    readonly property bool tested: test.test !== undefined
    // Changes are being put into this very instance.
    readonly property var testJob: tested && Crew.work.instanceId === inst.instanceId ? Crew.work : null
    readonly property bool testBusy: testJob !== null && ["looking", "getting", "checking"].indexOf(testJob.phase) >= 0

    // What it came back from its archive without.
    readonly property var missing: inst ? Storage.missingFiles[inst.instanceId] || [] : []
    readonly property bool gettingMissing: missing.length > 0 && Storage.working[inst.instanceId] !== undefined

    // Its last move to another version: the mods that wait for one, and the way back.
    readonly property InstanceMove move: InstanceMove {
        instance: tab.inst
    }
    readonly property var moveNote: move.note
    readonly property var waitingMods: moveNote.waiting || []
    readonly property bool moving: move.job.state === "working"
    readonly property bool moved: inst !== null && moveNote.to !== undefined && moveNote.seen !== true && (waitingMods.length > 0 || moveNote.canBack === true)

    // What friends' help changed here and can still be undone.
    readonly property var helped: inst && HelpDesk.revision >= 0 ? HelpDesk.changesIn(inst.instanceId) : []

    // The rows of the list, in the order they are drawn, so each knows whether it is the first.
    readonly property var rowKeys: {
        const keys = packProblems.map(p => p.problemId)
        for (const p of otherProblems)
            keys.push(p.problemId)
        if (missing.length > 0)
            keys.push("missing")
        // After what is wrong with this instance: signing in is the same for every one of them. With nothing else
        // wrong the first line says it, so it is a row only when that line gives way to the problems.
        if (signInNeeded && problems.length > 0)
            keys.push("signIn")
        if (moved)
            keys.push("moved")
        if (tested)
            keys.push("test")
        if (toldCrashes.length > 0)
            keys.push("told")
        if (helped.length > 0)
            keys.push("helped")
        if (sharing.busy)
            keys.push("shareBusy")
        if (packNotes.updateVersion.length > 0)
            keys.push("packUpdate")
        if (pendingUpdates.length > 0)
            keys.push("modUpdates")
        if (sharePush)
            keys.push("sharePush")
        if (sharePull)
            keys.push("sharePull")
        return keys
    }
    readonly property bool blocked: problems.length > 0 || signInNeeded

    function probe() {
        return { rows: rowKeys, blocked: blocked, healthKnown: healthKnown, crashWay: crashWay, crashWays: crashWays.map(w => w.key), goodDiff: goodDiff.length,
                 members: sharing.members.length, worlds: detail.worlds.all.length, screenshots: tab.shotCount, pack: pack,
                 packNotes: { state: packNotes.state, version: packNotes.version, forUpdate: packNotes.forUpdate, update: packNotes.updateVersion, length: packNotes.notes.length } }
    }

    function openPackInDiscover() {
        if (packNotes.projectKey.length > 0)
            host.navigate("discover", { projectId: packNotes.projectKey, type: "modpack", projectTab: "versions", packInstanceId: inst.instanceId })
    }

    function gigabytes(mb) {
        const g = mb / 1024
        return qsTr("%1 GB").arg(Format.number(g, g === Math.round(g) ? 0 : 1))
    }

    // "Survival, played 3 weeks ago", or the mode alone for a world never opened.
    function worldLine(world) {
        const mode = InstanceWords.mode(world.gameMode)
        return world.lastPlayed > 0 ? qsTr("%1, played %2").arg(mode).arg(Format.agoInside(world.lastPlayed)) : mode
    }

    // Another instance starts at the top, not where the last one was left.
    Connections {
        target: tab.host
        function onInstanceChanged() {
            flick.contentY = flick.originY - flick.topMargin
        }
    }

    Loader {
        id: tellDialog
        active: false
        sourceComponent: InstanceTellDialog {}
    }

    InstancePackNotes {
        id: packNotes
        instance: tab.inst
        // The site is only asked while this tab is the one on screen.
        active: tab.fromPack && tab.host.active && tab.host.tab === "overview"
    }

    Flickable {
        id: flick
        objectName: "overviewScroll"
        anchors.fill: parent
        topMargin: tab.host.fullInset + 20
        bottomMargin: 28
        contentWidth: width
        contentHeight: tab.wide ? Math.max(mainColumn.height, sideColumn.height) : mainColumn.height + tab.gap + sideColumn.height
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
            id: mainColumn
            x: tab.host.gutter
            width: tab.mainWidth
            spacing: tab.gap

            // The first line: what the instance is doing now, or that nothing stands in its way.
            Item {
                id: nowLine
                objectName: "overviewNow"
                width: parent.width
                height: !tab.healthKnown && !tab.gameOpen && !tab.fetching ? 40 : nowWords.height + (nowBar.visible ? 14 : 0)
                // Gone when something is wrong with the instance itself: "No problems found" over a problem would be a lie.
                visible: !tab.healthKnown || tab.gameOpen || tab.fetching || tab.problems.length === 0

                // A sign-in that ran out is the one thing in the way: the line says so instead of "No problems found",
                // and the banner's big button is the way to sign in.
                readonly property string mode: tab.fetching ? "fetching" : tab.launch.phase === "running" ? "running" : tab.launch.phase === "starting" ? "starting"
                                             : tab.signInNeeded ? "signIn" : "ready"

                // The place of the answer while the files are still being read: the height of the answer,
                // so nothing moves when it comes.
                Item {
                    visible: !tab.healthKnown && !tab.gameOpen && !tab.fetching
                    width: parent.width
                    height: 40

                    Skeleton { y: 2; width: 17; height: 17; radius: 9 }
                    Skeleton { x: 28; y: 3; width: 150; height: 11 }
                    Skeleton { x: 28; y: 23; width: Math.min(280, parent.width - 40); height: 9 }
                }

                Icon {
                    visible: !(!tab.healthKnown && !tab.gameOpen && !tab.fetching)
                    y: 1
                    name: nowLine.mode === "fetching" ? "download" : nowLine.mode === "ready" ? "check" : nowLine.mode === "signIn" ? "log-in" : "play"
                    size: 17
                    color: nowLine.mode === "fetching" ? tab.host.tint : nowLine.mode === "signIn" ? Theme.warning : nowLine.mode === "ready" ? Theme.positive : Theme.text
                }
                Column {
                    id: nowWords
                    visible: !(!tab.healthKnown && !tab.gameOpen && !tab.fetching)
                    x: 28
                    width: parent.width - x - (checkNow.visible ? checkNow.width + 12 : 0)
                    spacing: 2

                    Label {
                        width: parent.width
                        role: "strong"
                        text: {
                            switch (nowLine.mode) {
                            case "fetching": return qsTr("Downloading the game files")
                            case "running": return tab.launch.aside ? qsTr("Set aside") : qsTr("Playing now")
                            case "starting": return qsTr("Starting")
                            case "signIn": return tab.launch.fix === "signInAgain" ? qsTr("Ready once you sign in again") : qsTr("Ready once you sign in")
                            default: return qsTr("No problems found")
                            }
                        }
                    }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        role: "small"
                        color: Theme.textMuted
                        tabular: true
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                        text: {
                            const s = tab.look
                            switch (nowLine.mode) {
                            case "fetching":
                                return [tab.inst.stage, tab.inst.progress > 0.004 ? qsTr("%1%").arg(Math.round(tab.inst.progress * 100)) : ""].filter(t => t.length > 0).join(", ")
                            case "running":
                                return qsTr("Mods cannot be changed until the game closes. An update started now waits for it.")
                            case "starting":
                                return tab.launch.percent.length > 0 ? qsTr("%1, %2").arg(tab.launch.stage).arg(tab.launch.percent) : tab.launch.stage
                            }
                            if (!tab.hasMods)
                                return nowLine.mode === "signIn" ? (tab.launch.block.detail || "") : ""
                            if (tab.detail.content.loading || s.state === "checking")
                                return qsTr("Checking Modrinth and CurseForge for newer versions of the mods")
                            if (s.state === "failed" || s.state === "waiting") {
                                const again = s.retryAt > Date.now() ? " " + qsTr("Checks again by itself at %1.").arg(new Date(s.retryAt).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) : ""
                                return qsTr("Could not check for updates. %1").arg(s.problemText) + again
                            }
                            if (s.state === "ready" && s.checkedAt > 0)
                                // Files from neither site were not looked for, so nothing is claimed about them.
                                return tab.pendingUpdates.length > 0 || s.untracked > 0 ? qsTr("Checked for updates %1").arg(Format.agoInside(s.checkedAt))
                                                                     : qsTr("Every mod is up to date, checked %1").arg(Format.agoInside(s.checkedAt))
                            return s.everyHours > 0 ? qsTr("Mods are checked for updates every %1 hours").arg(s.everyHours)
                                                    : qsTr("Mods are checked for updates only when you ask")
                        }
                    }
                }
                Button {
                    id: checkNow
                    objectName: "checkUpdates"
                    visible: (nowLine.mode === "ready" || nowLine.mode === "signIn") && tab.healthKnown && tab.hasMods
                    anchors.right: parent.right
                    anchors.rightMargin: -rightPadding
                    y: Math.max(0, Math.round((nowWords.height - height) / 2))
                    variant: "ghost"
                    size: "sm"
                    iconName: "refresh-cw"
                    text: tab.look.state === "failed" || tab.look.state === "waiting" ? qsTr("Try again") : qsTr("Check now")
                    busy: tab.look.state === "checking"
                    onClicked: tab.detail.content.check()
                }
                ProgressBar {
                    id: nowBar
                    visible: nowLine.mode === "fetching"
                    x: 28
                    anchors.bottom: parent.bottom
                    width: Math.min(360, parent.width - x)
                    tone: tab.host.tint
                    value: tab.fetching ? tab.inst.progress : 0
                }
            }

            EveningLine {
                width: parent.width
                inst: tab.inst
                // One question at a time, and a crash comes before all of them.
                quiet: askMods.put || tab.detail.health.crash !== null
            }

            InstanceAskMods {
                id: askMods
                width: parent.width
                inst: tab.inst
                reading: tab.detail.ready.content !== true || tab.detail.content.loading
                items: reading ? [] : tab.detail.content.items
                playing: tab.gameOpen || tab.fetching
            }

            // What stands in the way of the next launch, then what is waiting. Only there when something is.
            Panel {
                id: attention
                objectName: "overviewAttention"
                visible: tab.rowKeys.length > 0
                width: parent.width
                height: rows.height

                Column {
                    id: rows
                    x: 16
                    width: parent.width - 32

                    component ProblemRow: InstanceAttentionRow {
                        id: problem

                        required property var modelData
                        readonly property bool fixing: tab.detail.health.fixing === modelData.problemId
                        readonly property bool crashed: modelData.kind === "crash"
                        // What changed since the last good game is shown under every crash. When going back is the thing to do, its
                        // own button is the row's action.
                        // Something was changed since: playing is what comes next, and the rest stays under Other ways.
                        readonly property bool waiting: crashed && tab.detail.health.crash !== null && tab.detail.health.crash.waiting === true
                        readonly property bool offersGoodSet: crashed && !waiting && tab.crashWay === "goBack" && tab.goodDiff.length > 0
                        readonly property string fixText: !crashed ? modelData.fixLabel : waiting || offersGoodSet || tab.crashWays.length === 0 ? "" : tab.crashWays[0].label
                        // Get Java runs on the row itself: its progress in place of the detail, Cancel in place of the button.
                        readonly property var java: crashed && tab.crashWay === "getJava" ? tab.detail.health.javaFetch : ({})
                        readonly property bool fetchingJava: InstanceWords.javaFetching(java)
                        readonly property bool javaFailed: java.state === "failed"

                        width: rows.width
                        first: tab.rowKeys[0] === modelData.problemId
                        iconName: modelData.severity === "warning" ? "triangle-alert" : "circle-alert"
                        tone: modelData.severity === "warning" ? Theme.warning : Theme.danger
                        title: modelData.title
                        detail: fetchingJava || javaFailed ? InstanceWords.javaFetchLine(java)
                                : crashed && fixing && tab.detail.health.fixStage.length > 0 ? tab.detail.health.fixStage : modelData.detail
                        actions: [
                            // The log is the crash's own action when the launcher has nothing to try, a small one beside a fix when it has.
                            IconButton {
                                visible: problem.crashed && (problem.fixText.length > 0 || problem.offersGoodSet || problem.waiting)
                                iconName: "scroll-text"
                                tip: qsTr("Open the log")
                                onClicked: tab.host.openTab("logs")
                            },
                            Button {
                                visible: problem.crashed && problem.fixText.length === 0 && !problem.offersGoodSet && !problem.waiting
                                size: "sm"
                                iconName: "scroll-text"
                                text: qsTr("Open the log")
                                onClicked: tab.host.openTab("logs")
                            },
                            Button {
                                id: fixButton
                                objectName: "fix-" + problem.modelData.problemId
                                visible: problem.fixText.length > 0
                                // A long label puts the buttons under the words (InstanceAttentionRow), where the
                                // fix may take the row's width less the buttons beside it; it is cut only past that.
                                width: Math.min(implicitWidth, rows.width - problem.textX - (otherWays.visible ? otherWays.implicitWidth + 6 : 0) - 40)
                                size: "sm"
                                variant: problem.fetchingJava ? "ghost" : "secondary"
                                text: problem.fetchingJava ? qsTr("Cancel") : problem.javaFailed ? qsTr("Try again") : problem.fixText
                                busy: problem.fixing
                                // Opening the folder is always fine; changing mods under a running game is not.
                                readonly property string wayKey: problem.crashed ? tab.crashWay : ""
                                enabled: (tab.detail.health.fixing.length === 0 || problem.fixing)
                                         && (problem.modelData.kind === "pack" || !tab.gameOpen || wayKey === "note" || wayKey === "getDependency" || wayKey === "getJava")
                                // What the way does, when it says more than its label.
                                tip: !enabled && problem.modelData.kind !== "pack" ? qsTr("Close the game first") : problem.crashed && tab.crashWays.length > 0 ? (tab.crashWays[0].detail || "") : ""
                                onClicked: {
                                    if (problem.fetchingJava)
                                        tab.detail.health.cancelJava()
                                    else if (problem.crashed)
                                        tab.host.runCrashAction(tab.crashWay)
                                    else if (problem.modelData.kind === "hunt")
                                        tab.host.resumeHunt()
                                    else
                                        tab.detail.health.fix(problem.modelData.problemId)
                                }
                            },
                            Button {
                                objectName: "dropHunt"
                                visible: problem.modelData.kind === "hunt"
                                variant: "ghost"
                                size: "sm"
                                text: qsTr("Stop")
                                tip: qsTr("Deletes the results so far. Your mods don't change.")
                                onClicked: tab.detail.health.forgetHunt()
                            },
                            Button {
                                objectName: "crashAskFriend"
                                visible: problem.crashed && !otherWays.visible && HelpDesk.available
                                variant: "ghost"
                                size: "sm"
                                text: tab.askText
                                onClicked: ShareFlow.askForHelp(tab.inst.instanceId)
                            },
                            // The rest, the same list the Logs tab has, without leaving the page.
                            Button {
                                id: otherWays
                                objectName: "crashOtherWays"
                                visible: problem.crashed && tab.crashWays.length > (problem.waiting ? 0 : 1)
                                variant: "ghost"
                                size: "sm"
                                text: qsTr("Other ways")
                                trailingIconName: "chevron-down"
                                onClicked: otherMenu.popup(otherWays, otherWays.width - 320, otherWays.height + 6)

                                // Built when it is first opened: most visits never open it.
                                LazyMenu {
                                    id: otherMenu
                                    prebuild: false
                                    menu: Menu {
                                        id: ways
                                        width: 320

                                        Instantiator {
                                            model: tab.crashWays.slice(problem.waiting ? 0 : 1)
                                            delegate: MenuItem {
                                                required property var modelData
                                                objectName: "overviewWay-" + modelData.key
                                                text: modelData.label
                                                iconName: modelData.icon
                                                enabled: !tab.gameOpen || modelData.key === "note" || modelData.key === "getDependency" || modelData.key === "getJava"
                                                onTriggered: tab.host.runCrashAction(modelData.key)
                                            }
                                            onObjectAdded: (index, object) => ways.insertItem(index, object)
                                            onObjectRemoved: (index, object) => ways.removeItem(object)
                                        }
                                        MenuItem {
                                            objectName: "overviewWay-post"
                                            text: qsTr("Write a post about it")
                                            iconName: "message-square"
                                            onTriggered: tab.host.openTab("logs", logs => logs.showPost())
                                        }
                                        MenuItem {
                                            objectName: "overviewWay-tell"
                                            visible: tab.packOwner.name !== undefined
                                            enabled: tab.packOwner.told !== true
                                            text: tab.packOwner.told === true ? qsTr("%1 knows about this crash").arg(tab.packOwner.name) : qsTr("Tell %1").arg(tab.packOwner.name || "")
                                            iconName: "send"
                                            onTriggered: {
                                                tellDialog.active = true
                                                tellDialog.item.look(tab.inst.instanceId, tab.packOwner)
                                            }
                                        }
                                        MenuItem {
                                            objectName: "overviewWay-friend"
                                            visible: HelpDesk.available
                                            text: tab.askText
                                            iconName: "life-buoy"
                                            onTriggered: ShareFlow.askForHelp(tab.inst.instanceId)
                                        }
                                    }
                                }
                            }
                        ]

                        // The Java on its way, under the words.
                        ProgressBar {
                            objectName: "crashJavaBar"
                            visible: problem.fetchingJava
                            width: Math.min(360, parent.width)
                            tone: tab.host.tint
                            indeterminate: !(problem.java.progress >= 0)
                            value: problem.fetchingJava ? Math.max(0, problem.java.progress) : 0
                        }

                        // Only built for the crash it belongs to.
                        Loader {
                            active: problem.crashed && !problem.waiting && tab.goodDiff.length > 0
                            visible: active
                            width: parent.width
                            sourceComponent: InstanceGoodSet {
                                objectName: "goodSet"
                                snapshot: tab.lastGood
                                diff: tab.goodDiff
                                busy: problem.fixing || (tab.inst !== null && (tab.inst.running || tab.inst.launching))
                                onGoBack: tab.host.goBackToGood(tab.lastGood)
                                onPutBack: line => tab.host.putBack(tab.lastGood, line)
                            }
                        }
                    }

                    Repeater {
                        model: tab.built ? tab.packProblems : null
                        ProblemRow {}
                    }

                    Repeater {
                        model: tab.built ? tab.otherProblems : null
                        ProblemRow {}
                    }

                    // Only under the instance's own problems; with nothing else wrong the first line says it. No
                    // button: the banner's Play button is the sign-in, and a second one here would only repeat it.
                    InstanceAttentionRow {
                        objectName: "missingFilesRow"
                        visible: tab.missing.length > 0
                        width: rows.width
                        first: tab.rowKeys[0] === "missing"
                        iconName: "triangle-alert"
                        tone: Theme.warning
                        title: qsTr("%Ln files are missing since it came back from its archive", "", tab.missing.length)
                        detail: tab.gettingMissing ? qsTr("Looking for them on Modrinth and CurseForge")
                              : tab.missing.length > 4 ? qsTr("%1 and %2 more. Portal looks for them again every time it starts.").arg(tab.missing.slice(0, 3).join(", ")).arg(tab.missing.length - 3)
                              : qsTr("%1. Portal looks for them again every time it starts.").arg(tab.missing.join(", "))
                        actions: [
                            Button {
                                objectName: "missingFilesGet"
                                size: "sm"
                                busy: tab.gettingMissing
                                enabled: !tab.gameOpen
                                tip: enabled ? "" : qsTr("Close the game first")
                                text: qsTr("Try again")
                                onClicked: Storage.getMissing(tab.inst.instanceId)
                            },
                            Button {
                                objectName: "missingFilesForget"
                                visible: !tab.gettingMissing
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Do without them")
                                tip: qsTr("Portal stops looking for them and asking before you play")
                                onClicked: Storage.forgetMissing(tab.inst.instanceId)
                            }
                        ]
                    }

                    InstanceAttentionRow {
                        objectName: "signInRow"
                        visible: tab.signInNeeded && tab.problems.length > 0
                        width: rows.width
                        first: tab.rowKeys[0] === "signIn"
                        iconName: "log-in"
                        tone: Theme.warning
                        title: tab.launch.block.title || ""
                        detail: tab.launch.block.detail || ""
                    }

                    InstanceAttentionRow {
                        objectName: "testRow"
                        visible: tab.tested
                        width: rows.width
                        first: tab.rowKeys[0] === "test"
                        iconName: "flask-conical"
                        tone: tab.host.tint
                        title: !tab.tested ? "" : tab.testBusy ? (tab.testJob.stage.length > 0 ? tab.testJob.stage : qsTr("Getting the changes"))
                             : tab.test.over ? qsTr("The test %1 is over").arg(tab.test.name)
                             : tab.test.news > 0 ? qsTr("%Ln new changes in the test %1", "", tab.test.news).arg(tab.test.name)
                             : qsTr("This is the test %1").arg(tab.test.name)
                        detail: !tab.tested || tab.testBusy ? "" : tab.testJob && tab.testJob.phase === "failed" ? tab.testJob.problem
                              : tab.test.over ? qsTr("This test won't get any more changes. You can keep playing it or delete it.")
                              : qsTr("This is separate from %1. Nothing you do here affects the pack or its worlds.").arg(tab.test.packName)
                        actions: [
                            Button {
                                objectName: "testBring"
                                visible: tab.tested && !tab.test.over && tab.test.news > 0
                                size: "sm"
                                busy: tab.testBusy
                                enabled: !tab.gameOpen
                                tip: enabled ? "" : qsTr("Close the game first")
                                text: qsTr("See what's new")
                                onClicked: Crew.showNews(tab.inst.instanceId)
                            },
                            Button {
                                objectName: "testAdd"
                                visible: tab.tested && !tab.test.over && tab.test.mayAdd === true
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Add to the test")
                                onClicked: {
                                    testAdd.active = true
                                    testAdd.item.look(tab.inst.instanceId)
                                }
                            }
                        ]

                        ProgressBar {
                            visible: tab.testBusy
                            width: Math.min(360, parent.width)
                            tone: tab.host.tint
                            value: tab.testJob ? tab.testJob.progress : 0
                        }
                    }

                    // What friends told about this pack, one row for each version and mod, the newest version alone.
                    InstanceAttentionRow {
                        id: movedRow
                        objectName: "movedRow"
                        visible: tab.moved
                        width: rows.width
                        first: tab.rowKeys[0] === "moved"
                        iconName: "package"
                        tone: tab.host.tint
                        title: !tab.moved ? "" : tab.waitingMods.length > 0 ? qsTr("%Ln mods are switched off since the move to Minecraft %1", "", tab.waitingMods.length).arg(tab.moveNote.to.minecraft)
                                                                         : qsTr("Moved from Minecraft %1 to %2").arg(tab.moveNote.from.minecraft).arg(tab.moveNote.to.minecraft)
                        detail: {
                            if (!tab.moved)
                                return ""
                            if (tab.moving)
                                return tab.move.job.stage
                            if (tab.waitingMods.length === 0)
                                return qsTr("If something doesn't work, you can go back. World backups are in the Worlds tab.")
                            const names = tab.waitingMods.slice(0, 3).map(m => m.title).join(", ")
                            return tab.waitingMods.length > 3 ? qsTr("%1 and %2 more. They had no version for it yet.").arg(names).arg(tab.waitingMods.length - 3) : qsTr("%1. They had no version for it yet.").arg(names)
                        }
                        actions: [
                            Button {
                                objectName: "movedLook"
                                visible: tab.waitingMods.length > 0
                                size: "sm"
                                busy: tab.move.lookingAgain || tab.moving
                                enabled: !tab.gameOpen
                                tip: enabled ? "" : qsTr("Close the game first")
                                text: qsTr("Look again")
                                onClicked: tab.move.lookAgain()
                            },
                            Button {
                                objectName: "movedBack"
                                visible: tab.moveNote.canBack === true && !tab.moving
                                size: "sm"
                                variant: "ghost"
                                enabled: !tab.gameOpen && !tab.move.lookingAgain
                                text: tab.moved ? qsTr("Go back to %1").arg(tab.moveNote.from.minecraft) : ""
                                onClicked: tab.host.askMoveBack(tab.move)
                            },
                            Button {
                                objectName: "movedSeen"
                                visible: !tab.moving && !tab.move.lookingAgain
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Hide")
                                onClicked: tab.move.markSeen()
                            }
                        ]
                    }

                    InstanceAttentionRow {
                        id: toldRow
                        objectName: "toldRow"
                        readonly property var told: tab.toldCrashes.length > 0 ? tab.toldCrashes[0] : null
                        readonly property int many: told ? told.names.length : 0
                        // The owner is one of the members and does not count.
                        readonly property int friends: Math.max(many, tab.sharing.members.length - 1)
                        visible: told !== null
                        width: rows.width
                        first: tab.rowKeys[0] === "told"
                        iconName: "circle-alert"
                        tone: tab.host.tint
                        title: !told ? "" : many === 1 ? qsTr("Version %1 crashed for %2").arg(told.version).arg(told.names[0])
                                                       : qsTr("Version %1 crashed for %2 of %3 friends").arg(told.version).arg(many).arg(friends)
                        detail: !told ? "" : told.mod.length > 0 ? qsTr("The crash points at %1. You can update it, or go back to the version before.").arg(told.mod)
                                                                 : qsTr("The reports name no single mod.")
                        actions: Button {
                            objectName: "toldShow"
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Take a look")
                            onClicked: HelpDesk.showWanted(toldRow.told.letter)
                        }
                    }

                    InstanceAttentionRow {
                        objectName: "helpedRow"
                        visible: tab.helped.length > 0
                        width: rows.width
                        first: tab.rowKeys[0] === "helped"
                        iconName: "life-buoy"
                        tone: tab.host.tint
                        title: qsTr("Help changed %Ln things here", "", tab.helped.length)
                        detail: tab.helped.length === 1 ? tab.helped[0].text : qsTr("Play for a while. You can undo what didn't help.")
                        actions: Button {
                            objectName: "helpedShow"
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Keep or undo")
                            onClicked: HelpDesk.showChanges(tab.inst.instanceId)
                        }
                    }

                    InstanceAttentionRow {
                        visible: tab.sharing.busy
                        width: rows.width
                        first: tab.rowKeys[0] === "shareBusy"
                        iconName: tab.sharing.role === "owner" ? "upload" : "download"
                        tone: tab.host.tint
                        title: tab.sharing.role === "owner" ? qsTr("Pushing to your friends") : qsTr("Getting the update")

                        ProgressBar {
                            width: Math.min(360, parent.width)
                            tone: tab.host.tint
                            value: tab.sharing.progress
                        }
                    }

                    // A newer version of the pack: said once, with the one button that gets it.
                    InstanceAttentionRow {
                        objectName: "packUpdate"
                        visible: packNotes.updateVersion.length > 0
                        width: rows.width
                        first: tab.rowKeys[0] === "packUpdate"
                        iconName: "package"
                        tone: tab.host.tint
                        title: tab.fromPack ? qsTr("%1 %2 is out").arg(tab.pack.title).arg(packNotes.updateVersion) : ""
                        detail: String(tab.pack.version || "").length > 0 ? qsTr("You have %1. Worlds and settings stay, and the update shows what changes before it starts.").arg(tab.pack.version)
                                                                         : qsTr("Worlds and settings stay, and the update shows what changes before it starts.")
                        actions: Button {
                            objectName: "packUpdateButton"
                            size: "sm"
                            iconName: "arrow-up"
                            text: qsTr("Update")
                            // Discover has the whole step (what changes, what stays, the way back). Without it, the older dialog.
                            onClicked: App.pages.indexOf("discover") >= 0 ? tab.openPackInDiscover() : App.openLegacy("updatePack", tab.inst.instanceId)
                        }
                    }

                    InstanceAttentionRow {
                        id: modUpdates
                        objectName: "modUpdates"
                        visible: tab.pendingUpdates.length > 0
                        width: rows.width
                        first: tab.rowKeys[0] === "modUpdates"
                        iconName: "arrow-up"
                        tone: tab.host.tint
                        title: qsTr("%Ln mod updates", "", tab.pendingUpdates.length)
                        detail: tab.heldUpdates > 0 ? qsTr("Update all skips the %Ln pinned mods.", "", tab.heldUpdates)
                                                    : ""
                        actions: [
                            Button {
                                variant: "ghost"
                                size: "sm"
                                text: qsTr("Review")
                                onClicked: tab.host.openTab("content", content => content.reviewUpdates(""))
                            },
                            Button {
                                objectName: "updateAll"
                                size: "sm"
                                iconName: "arrow-up"
                                text: qsTr("Update all")
                                busy: tab.detail.content.updating
                                onClicked: tab.detail.content.updateAll()
                            }
                        ]

                        Repeater {
                            model: tab.built ? tab.pendingUpdates.slice(0, 3) : null

                            Item {
                                id: pending

                                required property var modelData

                                // The two versions as the review says them, boiled down to what differs.
                                readonly property var offer: {
                                    const r = Updates.revision
                                    return tab.inst ? Updates.offerForFile(tab.inst.instanceId, pending.modelData.fileName) : ({})
                                }

                                width: parent.width
                                height: 26

                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - versions.width - 16
                                    text: pending.modelData.name
                                    role: "small"
                                    // A name written right to left would otherwise sit against the versions.
                                    horizontalAlignment: Text.AlignLeft
                                }
                                Row {
                                    id: versions
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6

                                    Spinner {
                                        visible: pending.modelData.updating
                                        size: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    VersionPair {
                                        anchors.verticalCenter: parent.verticalCenter
                                        room: pending.width * 0.55
                                        from: pending.offer.from || pending.modelData.version
                                        to: pending.offer.to || pending.modelData.updateVersion
                                        fromFull: pending.offer.fromFull || ""
                                        toFull: pending.offer.toFull || ""
                                        fromColor: Theme.textDim
                                        toColor: Theme.accentText
                                    }
                                }
                            }
                        }
                        Label {
                            visible: tab.pendingUpdates.length > 3
                            topPadding: 2
                            text: qsTr("and %1 more").arg(tab.pendingUpdates.length - 3)
                            role: "small"
                            color: Theme.textDim
                        }
                    }

                    InstanceAttentionRow {
                        visible: tab.sharePush
                        width: rows.width
                        first: tab.rowKeys[0] === "sharePush"
                        iconName: "upload"
                        tone: tab.host.tint
                        title: qsTr("Changes not pushed yet")
                        // The backend's own words: what changed when it knows, "Mods or settings changed since the last push" when not.
                        detail: qsTr("%1. Your friends get them when you push.").arg(tab.sharing.pendingDetail)
                        actions: Button {
                            objectName: "pushUpdate"
                            size: "sm"
                            iconName: "upload"
                            text: qsTr("Push update")
                            onClicked: tab.host.share("update")
                        }
                    }

                    InstanceAttentionRow {
                        visible: tab.sharePull
                        width: rows.width
                        first: tab.rowKeys[0] === "sharePull"
                        iconName: "download"
                        tone: tab.host.tint
                        title: tab.sharing.ownerName.length > 0 ? qsTr("%1 pushed a newer version").arg(tab.sharing.ownerName) : qsTr("A newer version of this shared pack is out")
                        detail: tab.sharing.appliedVersion >= 0 ? qsTr("You have version %1.").arg(tab.sharing.appliedVersion) : ""
                        actions: Button {
                            objectName: "getUpdate"
                            size: "sm"
                            iconName: "download"
                            text: qsTr("Get update")
                            onClicked: tab.host.share("update")
                        }
                    }
                }
            }

            // Where you were: the world played last with a way straight into it, then the ones before it.
            Column {
                objectName: "overviewWorlds"
                visible: tab.detail.worlds.all.length > 0
                width: parent.width
                spacing: 10

                SectionHeading {
                    width: parent.width
                    title: qsTr("Worlds")

                    Button {
                        variant: "ghost"
                        text: Format.count(tab.detail.worlds.all.length, qsTr("Open"), qsTr("All %1"))
                        trailingIconName: "arrow-right"
                        Accessible.name: qsTr("All worlds")
                        onClicked: tab.host.openTab("worlds")
                    }
                }

                Item {
                    width: parent.width
                    height: worldRows.height

                    Column {
                        id: worldRows
                        width: parent.width

                        Repeater {
                            model: tab.built ? tab.detail.worlds.all.slice(0, 4) : null

                            Item {
                                id: worldRow

                                required property var modelData
                                required property int index
                                // The one played last is the one most people come for: bigger, with a real button.
                                readonly property bool lead: index === 0
                                readonly property int art: lead ? 88 : 40
                                // After three weeks away, what was going on there is worth a look first.
                                readonly property bool longAgo: lead && modelData.lastPlayed > 0 && Date.now() - modelData.lastPlayed > 21 * 24 * 3600 * 1000

                                width: worldRows.width
                                height: lead ? Math.max(104, leadWords.height + 28) : 60

                                Accessible.role: Accessible.ListItem
                                Accessible.name: modelData.name
                                Accessible.description: tab.worldLine(modelData)

                                HoverHandler {
                                    id: worldHover
                                }
                                Rectangle {
                                    visible: !worldRow.lead
                                    anchors.fill: parent
                                    anchors.leftMargin: -10
                                    anchors.rightMargin: -10
                                    anchors.topMargin: 2
                                    radius: Theme.radius
                                    color: worldHover.hovered ? Theme.hover : "transparent"
                                }
                                Rectangle {
                                    visible: worldRow.index > 1
                                    width: parent.width
                                    height: 1
                                    color: Theme.line
                                }
                                Rectangle {
                                    id: worldArt
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: worldRow.art
                                    height: worldRow.art
                                    radius: worldRow.lead ? 14 : 8
                                    color: Theme.raised

                                    Loader {
                                        anchors.fill: parent
                                        active: String(worldRow.modelData.icon).length === 0
                                        sourceComponent: PixelGlyph {
                                            name: worldRow.modelData.folder
                                            cornerRadius: worldArt.radius
                                        }
                                    }
                                    Cover {
                                        anchors.fill: parent
                                        radius: worldArt.radius
                                        visible: String(worldRow.modelData.icon).length > 0
                                        source: worldRow.modelData.icon
                                        decodeSize: Qt.size(128, 128)
                                    }
                                }
                                Column {
                                    id: leadWords
                                    x: worldArt.x + worldArt.width + (worldRow.lead ? 20 : 14)
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - x - (worldRow.lead ? playWorld.width + 16 + (whereLeft.visible ? whereLeft.width + 6 : 0) : 40)
                                    spacing: worldRow.lead ? 4 : 2

                                    Label {
                                        id: worldName
                                        width: parent.width
                                        text: worldRow.modelData.name
                                        role: worldRow.lead ? "heading" : "strong"
                                        wrapMode: worldRow.lead ? Text.WordWrap : Text.NoWrap
                                        maximumLineCount: worldRow.lead ? 2 : 1
                                    }
                                    Label {
                                        width: parent.width
                                        text: tab.worldLine(worldRow.modelData)
                                        role: "small"
                                        color: Theme.textMuted
                                    }
                                    // What they told themselves to do next.
                                    Label {
                                        objectName: "worldNoteLine"
                                        width: parent.width
                                        visible: text.length > 0
                                        text: worldRow.lead && tab.host.tab === "overview" && tab.inst ? Library.pref("worldNote." + tab.inst.instanceId + "." + worldRow.modelData.folder, "") : ""
                                        role: "small"
                                        color: Theme.text
                                    }
                                }
                                // A name cut short is there whole on hover, and with the keyboard on the row's button.
                                Tip {
                                    text: worldRow.modelData.name
                                    shown: (worldHover.hovered || Pad.within(worldRow)) && worldName.truncated
                                    delay: 400
                                }
                                Button {
                                    id: whereLeft
                                    objectName: "whereLeftOff"
                                    visible: worldRow.longAgo && tab.mainWidth >= 640
                                    anchors.right: playWorld.left
                                    anchors.rightMargin: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    variant: "ghost"
                                    text: qsTr("Where you left off")
                                    onClicked: tab.host.aboutWorld(worldRow.modelData.folder)
                                }
                                Button {
                                    id: playWorld
                                    objectName: "playLastWorld"
                                    visible: worldRow.lead
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    iconName: "play"
                                    text: tab.mainWidth >= 520 ? qsTr("Play this world") : ""
                                    tip: tab.mainWidth >= 520 ? "" : qsTr("Play this world")
                                    onClicked: tab.detail.worlds.play(worldRow.modelData)
                                }
                                IconButton {
                                    visible: !worldRow.lead
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    iconName: "play"
                                    tip: qsTr("Play this world")
                                    onClicked: tab.detail.worlds.play(worldRow.modelData)
                                }
                            }
                        }
                    }
                }
            }

            // The newest pictures, as pictures.
            Column {
                id: shots
                objectName: "overviewShots"
                visible: tab.shotCount > 0
                width: parent.width
                spacing: 10

                readonly property real inner: width
                // The newest picture large, the ones before it in pairs beside it.
                readonly property int columns: inner >= 880 ? 4 : 3
                readonly property int placed: 1 + (columns - 2) * 2
                readonly property bool mosaic: tab.shotCount >= placed
                readonly property real cellWidth: Math.floor((inner - (columns - 1) * 8) / columns)
                readonly property real cellHeight: Math.round(cellWidth * 9 / 16)

                component Shot: T.AbstractButton {
                    id: thumb

                    required property var modelData
                    required property int index
                    property bool lead: false

                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    // Qt presses a button on Space alone.
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
                    onClicked: tab.host.showShot(index)

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Screenshot from %1").arg(Format.agoInside(modelData.taken))

                    contentItem: Cover {
                        radius: Theme.radius
                        // The large one is read from the picture itself, the small ones from their thumbnails.
                        source: thumb.lead ? thumb.modelData.file : thumb.modelData.thumbnail
                        decodeSize: thumb.lead ? Qt.size(960, 540) : Qt.size(384, 216)
                        zoom: thumb.hovered || thumb.visualFocus ? (thumb.lead ? 1.03 : 1.06) : 1
                        dim: thumb.down ? 0.2 : 0

                        Behavior on zoom {
                            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                        }
                    }
                    background: Item {
                        FocusRing {
                            visible: thumb.visualFocus
                        }
                    }
                }

                SectionHeading {
                    width: parent.width
                    title: qsTr("Screenshots")

                    Button {
                        variant: "ghost"
                        text: Format.count(tab.shotCount, qsTr("Open"), qsTr("All %1"))
                        trailingIconName: "arrow-right"
                        Accessible.name: qsTr("All screenshots")
                        onClicked: tab.host.openTab("screenshots")
                    }
                }
                Item {
                    objectName: "shotMosaic"
                    visible: shots.mosaic
                    width: parent.width
                    height: shots.cellHeight * 2 + 8

                    Repeater {
                        model: tab.built && shots.mosaic ? tab.shotList.slice(0, shots.placed) : []

                        Shot {
                            readonly property int place: index - 1
                            lead: index === 0
                            x: lead ? 0 : (2 + Math.floor(place / 2)) * (shots.cellWidth + 8)
                            y: lead ? 0 : (place % 2) * (shots.cellHeight + 8)
                            width: lead ? shots.cellWidth * 2 + 8 : shots.cellWidth
                            height: lead ? shots.cellHeight * 2 + 8 : shots.cellHeight
                        }
                    }
                }
                Row {
                    id: strip
                    readonly property int fit: Math.max(1, Math.floor((shots.inner + 8) / 148))
                    readonly property real thumbWidth: Math.floor((shots.inner - (fit - 1) * 8) / fit)
                    visible: !shots.mosaic
                    spacing: 8

                    Repeater {
                        model: !tab.built || shots.mosaic ? [] : tab.shotList.slice(0, strip.fit)

                        Shot {
                            width: strip.thumbWidth
                            height: Math.round(width * 9 / 16)
                        }
                    }
                }
            }

            // Nothing played here yet: one slot where the world and the pictures will be, not two empty sections.
            EmptyList {
                objectName: "overviewNothingYet"
                visible: tab.detail.ready.worlds === true && tab.detail.ready.screenshots === true
                         && tab.detail.worlds.all.length === 0 && tab.shotCount === 0
                width: parent.width
                stacked: false
                text: qsTr("No worlds or screenshots yet")
                detail: qsTr("Worlds you create and screenshots you take show up here.")
            }
        }

        Column {
            id: sideColumn
            x: tab.wide ? tab.host.gutter + tab.mainWidth + tab.columnGap : tab.host.gutter
            y: tab.wide ? 0 : mainColumn.height + tab.gap
            width: tab.sideWidth
            spacing: tab.gap

            // The pack: what it is, who makes it, which version this is and what that version changed.
            InstancePanel {
                id: packPanel
                objectName: "packPanel"
                visible: tab.fromPack
                width: parent.width
                // Its name stands in the banner already.
                title: tab.fromPack ? qsTr("About the pack") : ""
                note: packPanel.width > 520 ? (tab.pack.site ? qsTr("Modpack from %1").arg(tab.pack.site) : qsTr("Modpack")) : ""
                trailing: [
                    IconButton {
                        visible: tab.fromPack && String(tab.pack.page).length > 0
                        extent: 28
                        iconSize: 14
                        iconName: "external-link"
                        tip: tab.pack.site ? qsTr("Open the pack on %1").arg(tab.pack.site) : qsTr("Open the pack in the browser")
                        onClicked: App.openExternal(tab.pack.page)
                    },
                    IconButton {
                        objectName: "packInDiscover"
                        visible: packNotes.projectKey.length > 0 && App.pages.indexOf("discover") >= 0
                        extent: 28
                        iconSize: 14
                        iconName: "compass"
                        tip: qsTr("Versions, gallery and description")
                        onClicked: tab.openPackInDiscover()
                    }
                ]
                spacing: 10

                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: [String(tab.pack.version || "").length > 0 ? qsTr("Version %1").arg(tab.pack.version) : "",
                           String(tab.pack.author || "").length > 0 ? qsTr("by %1").arg(tab.pack.author) : ""].filter(t => t.length > 0).join(", ")
                    role: "small"
                    color: Theme.textDim
                }
                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: tab.fromPack ? tab.pack.summary : ""
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    lineHeight: 1.3
                }
                // How players rate it, and the player's own two thumbs. Not for a pack that only friends have.
                Flow {
                    id: packRating
                    objectName: "packRating"
                    readonly property var hit: packNotes.projectKey.length > 0 && !packNotes.projectKey.startsWith("gh:") ? ({ id: packNotes.projectKey, type: "modpack" }) : null
                    visible: hit !== null && (packMark.known || Reviews.thumbs)
                    width: parent.width
                    spacing: 14

                    RatingMark {
                        id: packMark
                        height: 28
                        hit: packRating.hit
                        worded: true
                    }
                    RateButtons {
                        id: packThumbs
                        visible: Reviews.thumbs && hit !== null
                        hit: packRating.hit
                        roomy: packPanel.width >= 460
                    }
                }
                // Right after the press, not every day after it.
                RateWords {
                    id: packWords
                    property bool fresh: false
                    visible: given && fresh
                    width: parent.width
                    hit: packRating.hit
                    Connections {
                        target: packThumbs
                        function onSaid(answer) { packWords.fresh = answer > 0 }
                    }
                }
                Label {
                    visible: packRating.visible && Reviews.thumbs && packThumbs.wait.length > 0
                    width: parent.width
                    text: packThumbs.wait
                    role: "small"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                }
                Column {
                    visible: packNotes.state === "ready" || packNotes.state === "loading"
                    width: parent.width
                    spacing: 6

                    Label {
                        width: parent.width
                        text: packNotes.forUpdate ? qsTr("What %1 changes").arg(packNotes.version) : qsTr("What changed in %1").arg(packNotes.version)
                        role: "group"
                        color: Theme.textMuted
                    }
                    Column {
                        visible: packNotes.state === "loading"
                        spacing: 8
                        Skeleton { width: Math.min(260, packPanel.width - 60); height: 9 }
                        Skeleton { width: Math.min(200, packPanel.width - 100); height: 9 }
                        Skeleton { width: Math.min(230, packPanel.width - 80); height: 9 }
                    }
                    Label {
                        id: packNotesText
                        property bool all: false
                        visible: packNotes.state === "ready"
                        width: parent.width
                        text: packNotes.notes
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        maximumLineCount: all ? 60 : 6
                        lineHeight: 1.3
                    }
                    Button {
                        visible: packNotes.state === "ready" && (packNotesText.truncated || packNotesText.all)
                        x: -10
                        variant: "ghost"
                        size: "sm"
                        text: packNotesText.all ? qsTr("Show less") : qsTr("Show more")
                        onClicked: packNotesText.all = !packNotesText.all
                    }
                }
            }

            // The facts that do not change from one day to the next, one per row.
            Item {
                id: facts
                objectName: "overviewFacts"
                width: parent.width
                height: factRows.height - 12

                readonly property var perf: tab.detail.performance
                readonly property var prefs: tab.detail.settings
                // Who has the pack is known once Modrinth has answered; until then the short form.
                readonly property bool hasMembers: tab.detail.has("sharingMembers") && tab.sharing.membersKnown
                readonly property string kinds: {
                    const counts = tab.detail.content.counts
                    const parts = []
                    if (counts.mod > 0) {
                        parts.push(qsTr("%Ln mods", "", counts.mod))
                        // The one thing about them the banner's count does not say.
                        const off = counts.mod - tab.detail.content.enabledCount
                        if (off > 0)
                            parts.push(qsTr("%1 switched off").arg(off))
                    }
                    if (counts.resourcepack > 0)
                        parts.push(qsTr("%Ln resource packs", "", counts.resourcepack))
                    if (counts.shaderpack > 0)
                        parts.push(qsTr("%Ln shaders", "", counts.shaderpack))
                    if (counts.datapack > 0)
                        parts.push(qsTr("%Ln data packs", "", counts.datapack))
                    return parts.join(", ")
                }

                Column {
                    id: factRows
                    // The first fact's words in line with what stands beside them.
                    y: -12
                    width: parent.width

                    // One line down the whole list: as far right as the longest label needs, and never past two fifths.
                    readonly property real labels: {
                        let widest = 112
                        for (const row of children) {
                            if (row.visible && row.labelNeeds !== undefined)
                                widest = Math.max(widest, row.labelNeeds)
                        }
                        return Math.min(widest, Math.max(112, Math.floor(width * 0.42)))
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        objectName: "factContent"
                        width: parent.width
                        first: true
                        opens: true
                        label: qsTr("Content")
                        value: tab.detail.content.loading ? qsTr("Reading the files") : facts.kinds.length > 0 ? facts.kinds : qsTr("Nothing added")
                        onOpen: tab.host.openTab("content")
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        objectName: "factSharing"
                        width: parent.width
                        label: qsTr("Sharing")
                        value: {
                            const s = tab.sharing
                            if (!s.shared)
                                return qsTr("Only on this PC")
                            const people = facts.hasMembers ? qsTr("%Ln people", "", s.members.length) : ""
                            if (s.role === "owner")
                                return people.length > 0 ? qsTr("Shared with %1").arg(people) : qsTr("Yours")
                            return s.ownerName.length > 0 ? qsTr("%1's pack").arg(s.ownerName) : qsTr("Joined")
                        }
                        detail: {
                            const s = tab.sharing
                            if (!s.shared)
                                return ""
                            const version = s.appliedVersion >= 0 ? qsTr("Version %1").arg(s.appliedVersion) : qsTr("Not pushed yet")
                            if (s.role === "owner" && s.lastPushed > 0)
                                return qsTr("%1, pushed %2").arg(version).arg(Format.agoInside(s.lastPushed))
                            if (s.role === "member" && !tab.sharePull && s.lastChange.length > 0)
                                return qsTr("%1. Last time: %2").arg(version).arg(s.lastChange.slice(0, 3).join(", "))
                            return version
                        }

                        // Shifted by the ghost buttons' own padding, so their words line up with the value's.
                        Row {
                            // Sharing itself is one of the buttons under the banner.
                            visible: tab.sharing.shared && (tab.sharing.role === "owner" || facts.hasMembers)
                            x: -10
                            spacing: 4
                            topPadding: 6

                            Button {
                                objectName: "inviteButton"
                                visible: tab.sharing.shared && tab.sharing.role === "owner"
                                variant: "ghost"
                                size: "sm"
                                iconName: "user-plus"
                                text: qsTr("Invite")
                                onClicked: tab.host.share("invite")
                            }
                            Button {
                                objectName: "membersButton"
                                visible: facts.hasMembers
                                variant: "ghost"
                                size: "sm"
                                iconName: "users"
                                text: qsTr("Members")
                                onClicked: tab.host.share("members")
                            }
                        }
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        objectName: "factMemory"
                        visible: tab.detail.has("performance")
                        width: parent.width
                        opens: true
                        label: qsTr("Memory")
                        value: qsTr("%1 of %2").arg(tab.gigabytes(facts.prefs.memoryMb)).arg(tab.gigabytes(facts.prefs.systemMemoryMb))
                        onOpen: tab.host.openTab("settings")
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        visible: tab.detail.has("boost")
                        width: parent.width
                        label: qsTr("Runtime boost")
                        value: facts.prefs.boost ? qsTr("On") : qsTr("Off")
                        // What is not measured is said once, here, and only while the boost would measure it.
                        detail: facts.prefs.boost && facts.perf.startupSeconds <= 0 ? qsTr("The next launch is timed") : ""
                        trailing: Switch {
                            objectName: "boostSwitch"
                            quiet: true
                            checked: facts.prefs.boost
                            onToggled: {
                                facts.prefs.boost = checked
                                checked = Qt.binding(() => facts.prefs.boost)
                            }
                            Accessible.name: qsTr("Runtime boost")
                        }
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        objectName: "startupStat"
                        // A launch the runtime timed, against the ones before it. Nothing to show until there is one.
                        visible: tab.detail.has("performance") && facts.perf.startupSeconds > 0
                        width: parent.width
                        label: qsTr("Startup")
                        value: qsTr("%1 s to the title screen").arg(facts.perf.startupSeconds)
                        detail: facts.perf.usualStartupSeconds > 0 ? qsTr("Usually %1 s").arg(facts.perf.usualStartupSeconds)
                                                                   : qsTr("Timed %1").arg(Format.agoInside(facts.perf.measuredAt))
                        Label {
                            objectName: "startupPart"
                            visible: text.length > 0
                            width: parent.width
                            text: facts.perf.startupPart
                            role: "small"
                            color: Theme.textDim
                            wrapMode: Text.WordWrap
                        }
                    }

                    InstanceFactRow {
                        id: howItRuns
                        labelWidth: factRows.labels
                        objectName: "runsStat"
                        // The last few games, measured while they were played. Nothing to show until there is one.
                        visible: tab.detail.has("performance") && facts.perf.games > 0
                        width: parent.width
                        label: qsTr("How it runs")
                        value: qsTr("%1 frames a second, %2 in the slow moments").arg(facts.perf.averageFps).arg(facts.perf.lowFps)
                        detail: {
                            const freezes = facts.perf.freezes > 0 ? qsTr("%Ln freezes", "", facts.perf.freezes) : qsTr("no freezes")
                            const games = facts.perf.games > 1 ? qsTr("The last %1 games, %2.").arg(facts.perf.games).arg(freezes) : qsTr("The last game, %1.").arg(freezes)
                            return [games, facts.perf.stoodIn, facts.perf.shift].filter(part => part.length > 0).join(" ")
                        }
                        // Gone as soon as the game may take another amount: the next games say whether that did it.
                        readonly property var advice: facts.perf.advice.to !== undefined && facts.perf.advice.from === facts.prefs.memoryMb ? facts.perf.advice : null

                        Label {
                            visible: howItRuns.advice !== null
                            width: parent.width
                            text: howItRuns.advice ? howItRuns.advice.text : ""
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                        }
                        Button {
                            objectName: "runsMemory"
                            visible: howItRuns.advice !== null
                            size: "sm"
                            text: howItRuns.advice ? qsTr("Give it %1").arg(tab.gigabytes(howItRuns.advice.to)) : ""
                            onClicked: {
                                const to = howItRuns.advice.to
                                facts.prefs.memoryMb = to
                                App.toast("success", qsTr("The game may take %1 from its next start").arg(tab.gigabytes(to)), "")
                            }
                        }
                    }

                    InstanceFactRow {
                        labelWidth: factRows.labels
                        visible: tab.inst !== null && tab.inst.size > 0
                        width: parent.width
                        label: qsTr("On disk")
                        value: tab.inst ? InstanceWords.bytes(tab.inst.size) : ""
                    }
                }
            }

            Item {
                width: parent.width
                height: notesTitle.height + 12 + notesBox.height

                Label {
                    id: notesTitle
                    text: qsTr("Notes")
                    role: "heading"
                }
                Label {
                    anchors.right: parent.right
                    anchors.baseline: notesTitle.baseline
                    text: qsTr("Saved")
                    role: "small"
                    color: Theme.textDim
                    opacity: savedFade.running ? 1 : 0

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.slow }
                    }
                }

                Rectangle {
                    id: notesBox
                    y: notesTitle.height + 12
                    width: parent.width
                    height: Math.max(84, notes.contentHeight + 20)
                    radius: Theme.radius
                    color: notes.activeFocus ? Theme.window : Theme.surface
                    border.width: 1
                    border.color: notes.activeFocus ? Theme.accentLine : Theme.line

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    TextEdit {
                        id: notes
                        objectName: "notesField"
                        anchors.fill: parent
                        anchors.margins: 10
                        text: tab.detail.settings.notes
                        color: Theme.text
                        selectionColor: Theme.alpha(Theme.accent, 0.4)
                        selectedTextColor: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: 13
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        activeFocusOnTab: true
                        // Tab moves on to the next control instead of typing a tab.
                        Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                        Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
                        onTextChanged: {
                            if (activeFocus && tab.detail.settings.notes !== text) {
                                tab.detail.settings.notes = text
                                savedFade.restart()
                            }
                        }

                        Accessible.role: Accessible.EditableText
                        Accessible.name: qsTr("Notes")
                        Accessible.multiLine: true
                    }
                    Label {
                        visible: notes.text.length === 0 && notes.preeditText.length === 0
                        x: 10
                        y: 10
                        width: parent.width - 20
                        text: qsTr("A server address, a seed, what to try next time.")
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Timer {
                        id: savedFade
                        interval: 1600
                    }
                }
            }
        }
    }
}
