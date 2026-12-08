import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// What matters about the instance right now: problems, updates, recent play,
// sharing and performance, with one action each.
Item {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var detail: host.detail
    readonly property real scrollY: flick.contentY - flick.originY + flick.topMargin

    readonly property int gap: 16
    readonly property bool wide: host.usable >= 780
    readonly property real leftWidth: wide ? Math.round((host.usable - gap) * 0.58) : host.usable
    readonly property real rightWidth: wide ? host.usable - gap - leftWidth : host.usable

    // Kept by the backend: asking the whole list of files for these would walk a thousand rows.
    readonly property var pendingUpdates: detail.content.updatable
    readonly property int heldUpdates: detail.content.heldCount

    // After a crash: the last set that closed the game cleanly, and what going back would change.
    readonly property var lastGood: detail.health.lastGood
    readonly property var goodDiff: detail.health.lastGoodDiff
    // What the launcher can do about the crash, best first. The first is the one the row offers.
    readonly property var crashWays: detail.health.crashActions
    readonly property string crashWay: crashWays.length > 0 ? crashWays[0].key : ""

    // Until the files have been read and looked over once, nothing is said about problems either way.
    readonly property bool healthKnown: detail.ready.health === true && !detail.content.loading && detail.health.lastChecked > 0
    // The pack this instance was made from, as its site describes it; empty for any other instance.
    readonly property var pack: inst ? inst.pack : ({})
    readonly property bool fromPack: pack.project !== undefined && String(pack.project).length > 0

    function probe() {
        return { crashWay: crashWay, crashWays: crashWays.map(w => w.key), goodDiff: goodDiff.length, members: detail.sharing.members.length,
                 healthKnown: healthKnown, pack: pack, packNotes: { state: packNotes.state, version: packNotes.version, forUpdate: packNotes.forUpdate, update: packNotes.updateVersion, length: packNotes.notes.length } }
    }

    function openPackInDiscover() {
        if (packNotes.projectKey.length > 0)
            host.navigate("discover", { projectId: packNotes.projectKey, type: "modpack", projectTab: "versions", packInstanceId: inst.instanceId })
    }

    // Another instance starts at the top, not where the last one was left.
    Connections {
        target: tab.host
        function onInstanceChanged() {
            flick.contentY = flick.originY - flick.topMargin
        }
    }

    InstancePackNotes {
        id: packNotes
        instance: tab.inst
        // The site is only asked while this tab is the one on screen.
        active: tab.fromPack && tab.host.active && tab.host.tab === "overview"
    }

    function gigabytes(mb) {
        const g = mb / 1024
        return qsTr("%1 GB").arg(g === Math.round(g) ? g : g.toFixed(1))
    }

    Flickable {
        id: flick
        objectName: "overviewScroll"
        anchors.fill: parent
        topMargin: tab.host.fullInset + 20
        bottomMargin: 28
        contentWidth: width
        contentHeight: leftColumn.y + (tab.wide ? Math.max(leftColumn.height, rightColumn.height) : leftColumn.height + tab.gap + rightColumn.height)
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

        // What is true of this instance, said once in large type before the cards.
        Item {
            id: ledger
            objectName: "ledger"
            x: tab.host.gutter
            width: tab.host.usable
            height: 70

            readonly property var facts: {
                const inst = tab.inst
                if (!inst)
                    return []
                const content = tab.detail.content
                const out = []
                out.push({ value: inst.playtime >= 60 ? Format.playtime(inst.playtime) : qsTr("Not yet"), label: qsTr("Played") })
                if (inst.running)
                    out.push({ value: qsTr("Now"), label: qsTr("Playing") })
                else if (inst.lastPlayed > 0)
                    out.push({ value: Format.ago(inst.lastPlayed), label: qsTr("Last played") })
                const mods = content.loading ? inst.modCount : (content.counts.mod || 0)
                if (inst.loader !== "Vanilla" || mods > 0)
                    out.push({ value: String(mods), label: !content.loading && content.enabledCount < mods ? qsTr("Mods, %1 switched on").arg(content.enabledCount) : mods === 1 ? qsTr("Mod") : qsTr("Mods") })
                const worlds = tab.detail.worlds.all.length
                out.push({ value: String(worlds), label: worlds === 1 ? qsTr("World") : qsTr("Worlds") })
                if (inst.created > 0)
                    out.push({ value: Qt.locale().toString(new Date(inst.created), "MMM yyyy"), label: qsTr("Made") })
                return out
            }
            // The last facts give way first when the window is narrow.
            readonly property int fit: Math.max(2, Math.min(facts.length, Math.floor(width / 224)))
            readonly property real each: Math.floor(width / Math.max(1, fit))

            Repeater {
                model: ledger.facts.slice(0, ledger.fit)

                Item {
                    id: fact

                    required property var modelData
                    required property int index

                    x: index * ledger.each
                    width: ledger.each
                    height: ledger.height

                    Rectangle {
                        visible: fact.index > 0
                        width: 1
                        height: parent.height - 8
                        y: 4
                        color: Theme.line
                    }
                    Column {
                        x: fact.index > 0 ? 20 : 0
                        width: parent.width - x - 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3

                        Label {
                            width: parent.width
                            text: fact.modelData.value
                            role: "display"
                            font.pixelSize: 34
                            tabular: true
                        }
                        Label {
                            width: parent.width
                            text: fact.modelData.label
                            role: "meta"
                            color: Theme.textDim
                        }
                    }
                }
            }
        }

        Column {
            id: leftColumn
            x: tab.host.gutter
            y: ledger.height + 22
            width: tab.leftWidth
            spacing: tab.gap

            // The pack: what it is, who makes it, which version this is and what that version changed.
            InstancePanel {
                id: packPanel
                objectName: "packPanel"
                visible: tab.fromPack
                width: parent.width
                title: tab.fromPack ? tab.pack.title : ""
                iconName: "package"
                iconTone: tab.host.tint
                note: packPanel.width > 520 ? (tab.pack.site ? qsTr("Modpack from %1").arg(tab.pack.site) : qsTr("Modpack")) : ""
                trailing: [
                    Button {
                        visible: tab.fromPack && String(tab.pack.page).length > 0
                        variant: "ghost"
                        size: "sm"
                        iconName: "external-link"
                        text: packPanel.width > 440 ? qsTr("Its page") : ""
                        tip: tab.pack.site ? qsTr("Open the pack on %1").arg(tab.pack.site) : qsTr("Open the pack in the browser")
                        onClicked: App.openExternal(tab.pack.page)
                    },
                    Button {
                        objectName: "packInDiscover"
                        visible: packNotes.projectKey.length > 0 && App.pages.indexOf("discover") >= 0
                        variant: "ghost"
                        size: "sm"
                        iconName: "compass"
                        text: packPanel.width > 440 ? qsTr("Versions") : ""
                        tip: qsTr("Versions, gallery and description")
                        onClicked: tab.openPackInDiscover()
                    }
                ]
                spacing: 12

                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: tab.fromPack ? tab.pack.summary : ""
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    lineHeight: 1.3
                }
                Row {
                    spacing: 18

                    Row {
                        visible: tab.fromPack && String(tab.pack.version).length > 0
                        spacing: 6
                        Label {
                            text: qsTr("Version")
                            role: "small"
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            text: tab.fromPack ? tab.pack.version : ""
                            role: "meta"
                            font.capitalization: Font.MixedCase
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    Row {
                        visible: tab.fromPack && String(tab.pack.author).length > 0
                        spacing: 6
                        Label {
                            text: qsTr("By")
                            role: "small"
                            color: Theme.textDim
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: Math.min(implicitWidth, packPanel.width - 260)
                            text: tab.fromPack ? tab.pack.author : ""
                            role: "small"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }

                // A newer version of the pack is out: say so plainly, with the one button that gets it.
                Rectangle {
                    objectName: "packUpdate"
                    visible: packNotes.updateVersion.length > 0
                    width: parent.width
                    height: 52
                    radius: Theme.radius
                    color: Theme.alpha(tab.host.tint, Theme.dark ? 0.12 : 0.1)

                    Icon {
                        x: 12
                        anchors.verticalCenter: parent.verticalCenter
                        name: "arrow-up"
                        size: 16
                        color: tab.host.tint
                    }
                    Column {
                        x: 38
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - packUpdateButton.width - 22
                        spacing: 1

                        Label {
                            width: parent.width
                            text: qsTr("Version %1 is out").arg(packNotes.updateVersion)
                            role: "strong"
                        }
                        Label {
                            width: parent.width
                            text: qsTr("Your worlds and settings stay. Updating shows what changes first.")
                            role: "small"
                            color: Theme.textMuted
                        }
                    }
                    Button {
                        id: packUpdateButton
                        objectName: "packUpdateButton"
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "primary"
                        iconName: "arrow-up"
                        text: qsTr("Update")
                        // Discover has the whole step (what changes, what stays, the way back). Without it, the older dialog.
                        onClicked: App.pages.indexOf("discover") >= 0 ? tab.openPackInDiscover() : App.openLegacy("updatePack", tab.inst.instanceId)
                    }
                }

                Column {
                    visible: packNotes.state === "ready" || packNotes.state === "loading"
                    width: parent.width
                    spacing: 6

                    Label {
                        text: packNotes.forUpdate ? qsTr("What %1 changes").arg(packNotes.version) : qsTr("What changed in %1").arg(packNotes.version)
                        role: "caption"
                        color: Theme.textDim
                    }
                    Column {
                        visible: packNotes.state === "loading"
                        spacing: 8
                        Skeleton { width: Math.min(360, packPanel.width - 60); height: 9 }
                        Skeleton { width: Math.min(280, packPanel.width - 100); height: 9 }
                        Skeleton { width: Math.min(320, packPanel.width - 80); height: 9 }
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
                        variant: "ghost"
                        size: "sm"
                        text: packNotesText.all ? qsTr("Show less") : qsTr("Show all of it")
                        onClicked: packNotesText.all = !packNotesText.all
                    }
                }
            }

            // Health
            InstancePanel {
                id: healthPanel
                objectName: "healthPanel"
                width: parent.width
                title: qsTr("Health")
                iconName: "heart-pulse"
                iconTone: !tab.healthKnown ? Theme.textDim : tab.detail.health.problems.length > 0 ? Theme.danger : Theme.positive
                note: tab.healthKnown && tab.detail.health.problems.length > 0 ? Format.count(tab.detail.health.problems.length, qsTr("1 problem"), qsTr("%1 problems")) : ""
                trailing: [
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: healthPanel.width > 380
                        text: tab.detail.health.checking || !tab.healthKnown ? qsTr("Checking") : qsTr("Checked %1").arg(Format.ago(tab.detail.health.lastChecked).toLowerCase())
                        role: "small"
                        color: Theme.textDim
                    },
                    IconButton {
                        extent: 28
                        iconName: "refresh-cw"
                        iconSize: 14
                        tip: qsTr("Check again")
                        enabled: !tab.detail.health.checking
                        onClicked: tab.detail.health.check()
                    }
                ]

                // The place of the answer while the files are still being read: the same height as "no problems",
                // so nothing moves when that turns out to be the answer.
                Item {
                    visible: !tab.healthKnown
                    width: parent.width
                    height: 44

                    Skeleton {
                        y: 4
                        width: 17
                        height: 17
                        radius: 9
                    }
                    Skeleton {
                        x: 29
                        y: 5
                        width: 150
                        height: 10
                    }
                    Skeleton {
                        x: 29
                        y: 24
                        width: Math.min(300, parent.width - 40)
                        height: 8
                    }
                }

                Repeater {
                    model: tab.healthKnown ? tab.detail.health.problems : []

                    Item {
                        id: problem

                        required property var modelData
                        required property int index
                        readonly property bool fixing: tab.detail.health.fixing === modelData.problemId
                        readonly property bool crashed: modelData.kind === "crash"
                        // The working set is shown in full when going back to it is the thing to do; its own button is then the row's action.
                        readonly property bool offersGoodSet: crashed && tab.crashWay === "goBack" && tab.goodDiff.length > 0
                        readonly property string fixText: !crashed ? modelData.fixLabel : offersGoodSet || tab.crashWays.length === 0 ? "" : tab.crashWays[0].label
                        // A long fix label would squeeze the words into a narrow column; it goes underneath instead.
                        readonly property bool stackedFix: fixes.implicitWidth > width * 0.38

                        width: parent.width
                        height: top.height + (offersGoodSet && goodSet.item ? goodSet.item.height + 14 : 0)

                        Item {
                            id: top
                            width: parent.width
                            height: Math.max(54, words.height + 22 + (problem.stackedFix ? fixes.height + 10 : 0))

                            Rectangle {
                                visible: problem.index > 0
                                width: parent.width
                                height: 1
                                color: Theme.line
                            }
                            Icon {
                                y: 15
                                name: problem.modelData.severity === "warning" ? "triangle-alert" : "circle-alert"
                                size: 17
                                color: problem.modelData.severity === "warning" ? Theme.warning : Theme.danger
                            }
                            Column {
                                id: words
                                x: 29
                                y: problem.stackedFix ? 12 : Math.round((parent.height - height) / 2)
                                width: problem.stackedFix ? parent.width - x : parent.width - x - fixes.width - 14
                                spacing: 2

                                Label {
                                    width: parent.width
                                    text: problem.modelData.title
                                    role: "strong"
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                }
                                Label {
                                    width: parent.width
                                    text: problem.modelData.detail
                                    role: "small"
                                    color: Theme.textMuted
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 3
                                    lineHeight: 1.25
                                }
                            }
                            Row {
                                id: fixes
                                x: problem.stackedFix ? 29 : parent.width - width
                                y: problem.stackedFix ? words.y + words.height + 10 : Math.round((parent.height - height) / 2)
                                spacing: 4

                                IconButton {
                                    visible: problem.modelData.kind === "crash"
                                    iconName: "scroll-text"
                                    tip: qsTr("Open the log")
                                    onClicked: tab.host.openTab("logs")
                                }
                                Button {
                                    objectName: "fix-" + problem.modelData.problemId
                                    visible: problem.fixText.length > 0
                                    text: problem.fixText
                                    busy: problem.fixing
                                    enabled: tab.detail.health.fixing.length === 0 || problem.fixing
                                    onClicked: problem.crashed ? tab.host.runCrashAction(tab.crashWay) : tab.detail.health.fix(problem.modelData.problemId)
                                }
                                // The rest are on the Logs tab, under the crash itself.
                                Button {
                                    objectName: "crashOtherWays"
                                    visible: problem.crashed && tab.crashWays.length > 1
                                    variant: "ghost"
                                    text: qsTr("Other ways")
                                    onClicked: tab.host.openTab("logs")
                                }
                            }
                        }

                        // Only built for the crash it belongs to.
                        Loader {
                            id: goodSet
                            active: problem.offersGoodSet
                            y: top.height
                            x: 29
                            width: parent.width - 29
                            sourceComponent: InstanceGoodSet {
                                objectName: "goodSet"
                                snapshot: tab.lastGood
                                diff: tab.goodDiff
                                onGoBack: tab.host.goBackToGood(tab.lastGood)
                            }
                        }
                    }
                }

                Item {
                    visible: tab.healthKnown && tab.detail.health.problems.length === 0
                    width: parent.width
                    height: 44

                    Icon {
                        y: 4
                        name: "circle-check"
                        size: 17
                        color: Theme.positive
                    }
                    Column {
                        x: 29
                        width: parent.width - x
                        spacing: 2

                        Label {
                            text: qsTr("No problems found")
                            role: "strong"
                        }
                        Label {
                            width: parent.width
                            text: tab.inst && tab.inst.lastPlayed > 0 ? qsTr("Mods, dependencies and the last launch all look fine.") : qsTr("Mods and dependencies look fine. It has not been launched yet.")
                            role: "small"
                            color: Theme.textMuted
                        }
                    }
                }
            }

            // Updates
            InstancePanel {
                id: updatesPanel
                objectName: "updatesPanel"
                visible: tab.detail.content.loading || tab.detail.content.count > 0
                width: parent.width
                title: qsTr("Updates")
                iconName: "circle-arrow-up"
                iconTone: tab.pendingUpdates.length > 0 ? Theme.accentText : Theme.textDim
                note: tab.pendingUpdates.length > 0 ? qsTr("%1 waiting").arg(tab.pendingUpdates.length) : ""
                // Where the updates backend stands for this instance, the same as the Content tab says it.
                readonly property var look: {
                    const r = Updates.revision
                    return tab.inst ? Updates.stateFor(tab.inst.instanceId) : ({})
                }
                trailing: [
                    Button {
                        objectName: "checkUpdates"
                        visible: tab.pendingUpdates.length === 0 && tab.detail.has("updates")
                        variant: "ghost"
                        size: "sm"
                        iconName: "refresh-cw"
                        text: updatesPanel.look.state === "failed" ? qsTr("Try now") : qsTr("Look now")
                        busy: updatesPanel.look.state === "checking"
                        onClicked: tab.detail.content.check()
                    },
                    Button {
                        visible: tab.pendingUpdates.length > 0
                        variant: "ghost"
                        size: "sm"
                        text: qsTr("Review")
                        onClicked: {
                            tab.host.openTab("content")
                            Qt.callLater(() => tab.host.currentTab.reviewUpdates(""))
                        }
                    },
                    Button {
                        objectName: "updateAll"
                        visible: tab.pendingUpdates.length > 0
                        size: "sm"
                        iconName: "arrow-up"
                        text: qsTr("Update all")
                        busy: tab.detail.content.updating
                        onClicked: tab.detail.content.updateAll()
                    }
                ]

                Repeater {
                    model: tab.pendingUpdates.slice(0, 3)

                    Item {
                        id: pending

                        required property var modelData
                        required property int index

                        // The two versions as the review says them, boiled down to what differs.
                        readonly property var offer: {
                            const r = Updates.revision
                            return tab.detail.content.instance ? Updates.offerForFile(tab.detail.content.instance.instanceId, pending.modelData.fileName) : ({})
                        }

                        width: parent.width
                        height: 30

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - versions.width - 16
                            text: pending.modelData.name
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
                    topPadding: 6
                    text: qsTr("and %1 more").arg(tab.pendingUpdates.length - 3)
                    role: "small"
                    color: Theme.textDim
                }
                Row {
                    visible: tab.heldUpdates > 0
                    topPadding: 8
                    spacing: 6

                    Icon {
                        name: "pin"
                        size: 12
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: Format.count(tab.heldUpdates, qsTr("1 mod is held at its version; Update all leaves it"), qsTr("%1 mods are held at their versions; Update all leaves them"))
                        role: "small"
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Label {
                    visible: tab.pendingUpdates.length === 0
                    width: parent.width
                    text: {
                        const s = updatesPanel.look
                        if (tab.detail.content.loading || s.state === "checking")
                            return qsTr("Looking for newer versions on Modrinth and CurseForge.")
                        if (s.state === "failed" || s.state === "waiting") {
                            const again = s.retryAt > Date.now() ? " " + qsTr("It tries again by itself at %1.").arg(new Date(s.retryAt).toLocaleTimeString(Qt.locale(), Locale.ShortFormat)) : ""
                            return qsTr("Could not look for updates. %1").arg(s.problemText) + again
                        }
                        if (s.state === "ready" && s.checkedAt > 0)
                            return qsTr("Everything is up to date, looked %1. Updates can be undone from History on the Content tab.").arg(Format.ago(s.checkedAt).toLowerCase())
                        return s.everyHours > 0 ? qsTr("Portal looks for newer versions on its own every %1 hours, and when it starts.").arg(s.everyHours)
                                                : qsTr("Portal looks for newer versions when you ask.")
                    }
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }

            // What is in it: the mods' own icons, as many as one row holds.
            InstancePanel {
                id: insidePanel
                objectName: "insidePanel"
                visible: !tab.detail.content.loading && tab.detail.content.count > 0
                width: parent.width
                title: qsTr("Content")
                iconName: "puzzle"
                trailing: Button {
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("Open")
                    onClicked: tab.host.openTab("content")
                }
                spacing: 12

                readonly property int tile: 40
                readonly property int fit: Math.max(1, Math.floor((width - pad * 2 + 8) / (tile + 8)))
                // Only as far down the list as it takes to fill the row.
                readonly property var faces: {
                    const all = tab.detail.content.items
                    const out = []
                    for (let i = 0; i < all.length && out.length < fit; i++) {
                        if (all[i].kind === "mod" && all[i].enabled && String(all[i].icon).length > 0)
                            out.push(all[i])
                    }
                    return out
                }
                readonly property int rest: Math.max(0, (tab.detail.content.counts.mod || 0) - Math.max(0, faces.length - 1))
                readonly property string kinds: {
                    const counts = tab.detail.content.counts
                    const parts = []
                    if (counts.mod > 0)
                        parts.push(Format.count(counts.mod, qsTr("1 mod"), qsTr("%1 mods")))
                    if (counts.resourcepack > 0)
                        parts.push(Format.count(counts.resourcepack, qsTr("1 resource pack"), qsTr("%1 resource packs")))
                    if (counts.shaderpack > 0)
                        parts.push(Format.count(counts.shaderpack, qsTr("1 shader"), qsTr("%1 shaders")))
                    if (counts.datapack > 0)
                        parts.push(Format.count(counts.datapack, qsTr("1 data pack"), qsTr("%1 data packs")))
                    return parts.join(", ")
                }

                Row {
                    visible: insidePanel.faces.length > 1
                    spacing: 8

                    Repeater {
                        // The last place in the row says how many more there are.
                        model: insidePanel.faces.length > 1 ? (insidePanel.rest > 0 ? insidePanel.faces.slice(0, insidePanel.faces.length - 1) : insidePanel.faces) : []

                        Item {
                            id: face

                            required property var modelData

                            width: insidePanel.tile
                            height: insidePanel.tile

                            Cover {
                                anchors.fill: parent
                                radius: 9
                                source: face.modelData.icon
                                decodeSize: Qt.size(80, 80)
                                placeholder: Theme.raised
                            }
                            HoverHandler {
                                id: faceHover
                            }
                            Tip {
                                text: face.modelData.name
                                shown: faceHover.hovered
                                delay: 200
                            }
                        }
                    }
                    Rectangle {
                        visible: insidePanel.rest > 0
                        width: insidePanel.tile
                        height: insidePanel.tile
                        radius: 9
                        color: Theme.raised

                        Label {
                            anchors.centerIn: parent
                            text: "+" + insidePanel.rest
                            role: "meta"
                            color: Theme.textMuted
                        }
                    }
                }
                Label {
                    width: parent.width
                    text: insidePanel.kinds
                    color: Theme.textMuted
                }
            }

            // Recent worlds
            InstancePanel {
                width: parent.width
                title: qsTr("Worlds")
                iconName: "globe"
                trailing: Button {
                    visible: tab.detail.worlds.all.length > 0
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("All worlds")
                    onClicked: tab.host.openTab("worlds")
                }

                Repeater {
                    model: tab.detail.worlds.all.slice(0, 3)

                    Item {
                        id: worldRow

                        required property var modelData

                        width: parent.width
                        height: 50

                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: -8
                            anchors.rightMargin: -8
                            anchors.topMargin: 1
                            anchors.bottomMargin: 1
                            radius: Theme.radius
                            color: worldHover.hovered ? Theme.raised : "transparent"
                        }
                        HoverHandler {
                            id: worldHover
                        }
                        Rectangle {
                            id: worldIcon
                            anchors.verticalCenter: parent.verticalCenter
                            width: 36
                            height: 36
                            radius: 8
                            color: Theme.raised

                            Loader {
                                anchors.fill: parent
                                active: String(worldRow.modelData.icon).length === 0
                                sourceComponent: PixelGlyph {
                                    name: worldRow.modelData.folder
                                    cornerRadius: 8
                                }
                            }
                            Cover {
                                id: worldArt
                                anchors.fill: parent
                                radius: 8
                                visible: String(worldRow.modelData.icon).length > 0
                                source: worldRow.modelData.icon
                                decodeSize: Qt.size(128, 72)
                            }
                        }
                        Column {
                            x: 48
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 44
                            spacing: 2

                            Label {
                                width: parent.width
                                text: worldRow.modelData.name
                                role: "strong"
                            }
                            Label {
                                width: parent.width
                                text: InstanceWords.mode(worldRow.modelData.gameMode) + "  /  " + Format.ago(worldRow.modelData.lastPlayed)
                                role: "small"
                                color: Theme.textMuted
                            }
                        }
                        IconButton {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "play"
                            tip: qsTr("Play this world")
                            onClicked: tab.detail.worlds.play(worldRow.modelData)
                        }
                    }
                }
                Label {
                    visible: tab.detail.worlds.all.length === 0
                    width: parent.width
                    text: qsTr("No worlds yet. They show up here after you create one in game.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }

            // Recent screenshots
            InstancePanel {
                id: shotsPanel
                width: parent.width
                title: qsTr("Screenshots")
                iconName: "camera"
                trailing: Button {
                    visible: tab.detail.screenshots.all.length > 0
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("All %1").arg(tab.detail.screenshots.all.length)
                    onClicked: tab.host.openTab("screenshots")
                }

                component Shot: T.AbstractButton {
                    id: thumb

                    required property var modelData
                    required property int index
                    property bool lead: false

                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    onClicked: tab.host.showShot(index)

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Screenshot from %1").arg(Format.ago(modelData.taken))

                    contentItem: Cover {
                        radius: Theme.radius
                        // The large one is read from the picture itself, the small ones from their thumbnails.
                        source: thumb.lead ? thumb.modelData.file : thumb.modelData.thumbnail
                        decodeSize: thumb.lead ? Qt.size(960, 540) : Qt.size(384, 216)
                        zoom: thumb.hovered ? (thumb.lead ? 1.03 : 1.06) : 1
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

                readonly property real inner: width - pad * 2
                // The newest picture large, the ones before it in pairs beside it.
                readonly property int columns: inner >= 880 ? 4 : 3
                readonly property int placed: 1 + (columns - 2) * 2
                readonly property bool mosaic: tab.detail.screenshots.all.length >= placed
                readonly property real cellWidth: Math.floor((inner - (columns - 1) * 8) / columns)
                readonly property real cellHeight: Math.round(cellWidth * 9 / 16)

                Item {
                    objectName: "shotMosaic"
                    visible: shotsPanel.mosaic
                    width: parent.width
                    height: shotsPanel.cellHeight * 2 + 8

                    Repeater {
                        model: shotsPanel.mosaic ? tab.detail.screenshots.all.slice(0, shotsPanel.placed) : []

                        Shot {
                            readonly property int place: index - 1
                            lead: index === 0
                            x: lead ? 0 : (2 + Math.floor(place / 2)) * (shotsPanel.cellWidth + 8)
                            y: lead ? 0 : (place % 2) * (shotsPanel.cellHeight + 8)
                            width: lead ? shotsPanel.cellWidth * 2 + 8 : shotsPanel.cellWidth
                            height: lead ? shotsPanel.cellHeight * 2 + 8 : shotsPanel.cellHeight
                        }
                    }
                }
                Row {
                    id: strip
                    readonly property int fit: Math.max(1, Math.floor((shotsPanel.inner + 8) / 148))
                    readonly property real thumbWidth: Math.floor((shotsPanel.inner - (fit - 1) * 8) / fit)
                    visible: !shotsPanel.mosaic && tab.detail.screenshots.all.length > 0
                    spacing: 8

                    Repeater {
                        model: shotsPanel.mosaic ? [] : tab.detail.screenshots.all.slice(0, strip.fit)

                        Shot {
                            width: strip.thumbWidth
                            height: Math.round(width * 9 / 16)
                        }
                    }
                }
                Label {
                    visible: tab.detail.screenshots.all.length === 0
                    width: parent.width
                    text: qsTr("Press F2 in game to take one. It lands here.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }
        }

        Column {
            id: rightColumn
            x: tab.wide ? tab.host.gutter + tab.leftWidth + tab.gap : tab.host.gutter
            y: tab.wide ? leftColumn.y : leftColumn.y + leftColumn.height + tab.gap
            width: tab.rightWidth
            spacing: tab.gap

            // Playtime, last 14 days
            InstancePanel {
                id: playPanel
                objectName: "playtimePanel"
                // The total is in the large type at the top; this card is for the days, when they are known.
                visible: tab.detail.has("playtimeDaily")
                width: parent.width
                title: qsTr("Playtime")
                iconName: "clock"
                note: tab.detail.has("playtimeDaily") ? qsTr("Last 14 days") : ""

                readonly property var days: tab.detail.playtimeDaily
                readonly property int total: days.reduce((sum, v) => sum + v, 0)
                readonly property int peak: Math.max(1, days.reduce((m, v) => Math.max(m, v), 0))

                Row {
                    spacing: 10

                    Label {
                        id: totalLabel
                        text: tab.detail.has("playtimeDaily") ? (playPanel.total >= 60 ? Format.playtime(playPanel.total) : qsTr("Not played"))
                                                              : (tab.inst && tab.inst.playtime >= 60 ? Format.playtime(tab.inst.playtime) : qsTr("Not played"))
                        role: "heading"
                        tabular: true
                    }
                    Label {
                        anchors.baseline: totalLabel.baseline
                        text: tab.detail.has("playtimeDaily") && tab.inst && tab.inst.playtime >= 60 ? qsTr("%1 in total").arg(Format.playtime(tab.inst.playtime)) : ""
                        role: "small"
                        color: Theme.textDim
                    }
                }
                Item {
                    width: 1
                    height: 14
                }
                Row {
                    id: chart
                    visible: tab.detail.has("playtimeDaily")
                    width: parent.width
                    height: tab.detail.has("playtimeDaily") ? 86 : 0
                    spacing: 5

                    Repeater {
                        model: 14

                        Item {
                            id: day

                            required property int index
                            readonly property int seconds: playPanel.days.length > index ? playPanel.days[index] : 0
                            readonly property var date: new Date(Date.now() - (13 - index) * 86400000)
                            readonly property bool today: index === 13

                            width: (chart.width - 13 * chart.spacing) / 14
                            height: chart.height

                            HoverHandler {
                                id: dayHover
                            }
                            Rectangle {
                                anchors.bottom: dayLabel.top
                                anchors.bottomMargin: 6
                                width: parent.width
                                height: day.seconds > 0 ? Math.max(4, Math.round(64 * day.seconds / playPanel.peak)) : 3
                                radius: Math.min(3, height / 2)
                                color: day.seconds === 0 ? Theme.hover : day.today ? Theme.accent : dayHover.hovered ? Theme.mix(Theme.surface, Theme.accent, 0.62) : Theme.mix(Theme.surface, Theme.accent, 0.4)

                                Behavior on height {
                                    NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                                }
                            }
                            Label {
                                id: dayLabel
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: Qt.locale().dayName(day.date.getDay(), Locale.NarrowFormat)
                                role: "meta"
                                color: day.today ? Theme.text : Theme.textDim
                            }
                            Tip {
                                text: Qt.locale().toString(day.date, "ddd d MMM") + ": " + (day.seconds >= 60 ? Format.playtime(day.seconds) : qsTr("not played"))
                                shown: dayHover.hovered
                                delay: 120
                            }
                        }
                    }
                }
            }

            // Sharing
            InstancePanel {
                id: sharePanel
                objectName: "sharingPanel"
                width: parent.width
                title: qsTr("Sharing")
                iconName: "users"

                readonly property var sharing: tab.detail.sharing
                // Who has the pack is known once Modrinth has answered; until then the panel shows the short form.
                readonly property bool hasMembers: tab.detail.has("sharingMembers") && sharing.membersKnown
                readonly property int behind: sharing.memberVersionsKnown ? sharing.members.filter(m => !m.upToDate).length : 0

                Column {
                    visible: !sharePanel.sharing.shared
                    width: parent.width
                    spacing: 12

                    Label {
                        width: parent.width
                        text: qsTr("Only on this PC. Share it and your friends get the same mods and settings, and every update you push.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                    Button {
                        objectName: "shareButton"
                        iconName: "send"
                        text: qsTr("Share with friends")
                        onClicked: tab.host.share("")
                    }
                }

                Column {
                    visible: sharePanel.sharing.shared
                    width: parent.width
                    spacing: 12

                    Row {
                        spacing: 10

                        Avatar {
                            visible: !sharePanel.hasMembers
                            size: 30
                            name: sharePanel.sharing.ownName
                            image: sharePanel.sharing.ownFace
                        }
                        Row {
                            visible: sharePanel.hasMembers
                            spacing: -7
                            Repeater {
                                model: sharePanel.sharing.members.slice(0, 5)
                                Avatar {
                                    required property var modelData
                                    required property int index
                                    z: 10 - index
                                    size: 30
                                    name: modelData.name
                                    image: sharePanel.sharing.faceOf(modelData.name)
                                    presence: !sharePanel.sharing.memberVersionsKnown || modelData.upToDate ? "" : "away"
                                }
                            }
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1

                            Label {
                                text: sharePanel.hasMembers ? Format.count(sharePanel.sharing.members.length, qsTr("1 person"), qsTr("%1 people")) + (sharePanel.sharing.role === "owner" ? qsTr(", you own it") : "")
                                                            : (sharePanel.sharing.role === "owner" ? qsTr("You own this shared pack") : qsTr("You joined this shared pack"))
                                role: "strong"
                            }
                            Label {
                                text: sharePanel.hasMembers && sharePanel.sharing.lastPushed > 0
                                      ? qsTr("Last pushed %1").arg(Format.ago(sharePanel.sharing.lastPushed).toLowerCase()) + (sharePanel.behind > 0 ? qsTr(", %1 behind").arg(sharePanel.behind) : "")
                                      : (sharePanel.sharing.appliedVersion >= 0 ? qsTr("Version %1").arg(sharePanel.sharing.appliedVersion) : qsTr("Not pushed yet"))
                                role: "small"
                                color: Theme.textMuted
                            }
                        }
                    }

                    Label {
                        width: parent.width
                        visible: text.length > 0
                        text: {
                            const s = sharePanel.sharing
                            if (s.busy)
                                return s.role === "owner" ? qsTr("Pushing to your friends") : qsTr("Getting the update")
                            if (s.role === "owner") {
                                if (s.pendingChanges > 0)
                                    return qsTr("Not pushed yet: %1. Push to give your friends the changes.").arg(s.pendingDetail.charAt(0).toLowerCase() + s.pendingDetail.slice(1))
                                // Which version each member is on is not something the service tells.
                                return s.memberVersionsKnown ? qsTr("Everyone has your latest version.") : qsTr("Nothing new since the last push.")
                            }
                            if (s.updateAvailable)
                                return qsTr("The owner pushed changes you do not have yet.")
                            return s.lastChange.length > 0 ? qsTr("The last update changed: %1.").arg(s.lastChange.slice(0, 3).join(", ")) : ""
                        }
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                    ProgressBar {
                        visible: sharePanel.sharing.busy
                        tone: tab.host.tint
                        width: parent.width
                        value: sharePanel.sharing.progress
                    }
                    Row {
                        visible: !sharePanel.sharing.busy
                        spacing: 8

                        Button {
                            objectName: "pushUpdate"
                            visible: sharePanel.sharing.role === "owner"
                            iconName: "upload"
                            text: qsTr("Push update")
                            enabled: sharePanel.sharing.pendingChanges > 0
                            onClicked: tab.host.share("update")
                        }
                        Button {
                            visible: sharePanel.sharing.role === "member"
                            iconName: "download"
                            objectName: "getUpdate"
                            text: sharePanel.sharing.updateAvailable ? qsTr("Get update") : qsTr("Check for update")
                            onClicked: tab.host.share("update")
                        }
                        Button {
                            objectName: "membersButton"
                            visible: sharePanel.hasMembers
                            variant: "ghost"
                            iconName: "users"
                            text: qsTr("Members")
                            onClicked: tab.host.share("members")
                        }
                        Button {
                            visible: sharePanel.sharing.role === "owner"
                            variant: "ghost"
                            objectName: "inviteButton"
                            iconName: "user-plus"
                            text: qsTr("Invite")
                            onClicked: tab.host.share("invite")
                        }
                    }
                }
            }

            // Performance
            InstancePanel {
                id: perfPanel
                objectName: "performancePanel"
                visible: tab.detail.has("performance")
                width: parent.width
                title: qsTr("Performance")
                iconName: "gauge"

                readonly property var perf: tab.detail.performance
                readonly property var prefs: tab.detail.settings

                component Stat: Column {
                    property string caption
                    property string value
                    property string sub
                    spacing: 1

                    Label {
                        text: parent.caption
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        text: parent.value
                        role: "display"
                        font.pixelSize: 30
                    }
                    Label {
                        width: parent.width
                        text: parent.sub
                        role: "small"
                        color: Theme.textDim
                    }
                }

                Item {
                    width: parent.width
                    height: Math.max(40, boostWords.implicitHeight + 4)

                    Column {
                        id: boostWords
                        width: parent.width - 54
                        spacing: 2

                        Label {
                            text: qsTr("Runtime boost")
                            role: "strong"
                        }
                        // Long enough to wrap in a narrow card; it is never cut off.
                        Label {
                            width: parent.width
                            text: perfPanel.prefs.boost ? qsTr("On. Portal Runtime tunes Java, the game's process and which graphics card it uses, and times each launch.")
                                                        : qsTr("Off. The game starts the way the launcher always started it.")
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                    }
                    Switch {
                        objectName: "boostSwitch"
                        quiet: true
                        anchors.right: parent.right
                        y: 4
                        checked: perfPanel.prefs.boost
                        onToggled: {
                            perfPanel.prefs.boost = checked
                            checked = Qt.binding(() => perfPanel.prefs.boost)
                        }
                        Accessible.name: qsTr("Runtime boost")
                    }
                }
                Item {
                    width: 1
                    height: 14
                }
                Row {
                    id: stats
                    width: parent.width

                    // Frame rates need a benchmark, which this launcher cannot run yet.
                    readonly property bool frames: tab.detail.has("benchmark")
                    readonly property real each: width / (frames ? 3 : 2)

                    Stat {
                        width: stats.each
                        caption: qsTr("Memory")
                        value: tab.gigabytes(perfPanel.prefs.memoryMb)
                        sub: qsTr("of %1").arg(tab.gigabytes(perfPanel.prefs.systemMemoryMb))
                    }
                    Stat {
                        objectName: "startupStat"
                        width: stats.each
                        caption: qsTr("Startup")
                        value: perfPanel.perf.startupSeconds > 0 ? qsTr("%1 s").arg(perfPanel.perf.startupSeconds) : "--"
                        // The time to the title screen of the last launch Portal Runtime timed, against the ones before it.
                        sub: perfPanel.perf.usualStartupSeconds > 0 ? qsTr("usually %1 s").arg(perfPanel.perf.usualStartupSeconds)
                           : perfPanel.perf.startupSeconds > 0 ? qsTr("to the title screen, %1").arg(Format.ago(perfPanel.perf.measuredAt).toLowerCase())
                           : perfPanel.prefs.boost ? qsTr("timed on the next launch") : qsTr("timed while the boost is on")
                    }
                    Stat {
                        visible: stats.frames
                        width: stats.each
                        caption: qsTr("Average FPS")
                        value: perfPanel.perf.averageFps > 0 ? perfPanel.perf.averageFps : "--"
                        sub: perfPanel.perf.baselineFps > 0 ? qsTr("%1 unboosted").arg(perfPanel.perf.baselineFps) : qsTr("not measured")
                    }
                }
                Item {
                    visible: stats.frames
                    width: 1
                    height: 14
                }
                Item {
                    visible: stats.frames
                    width: parent.width
                    height: 34

                    Button {
                        id: benchButton
                        objectName: "runBenchmark"
                        visible: !perfPanel.perf.benchmarking
                        iconName: "timer"
                        text: qsTr("Run benchmark")
                        onClicked: perfPanel.perf.runBenchmark()
                    }
                    Label {
                        visible: !perfPanel.perf.benchmarking
                        anchors.left: benchButton.right
                        anchors.leftMargin: 12
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: perfPanel.perf.measuredAt > 0 ? qsTr("Measured %1").arg(Format.ago(perfPanel.perf.measuredAt).toLowerCase()) : qsTr("Takes about two minutes")
                        role: "small"
                        color: Theme.textDim
                    }
                    Column {
                        visible: perfPanel.perf.benchmarking
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - cancelBench.width - 12
                        spacing: 7

                        Label {
                            text: perfPanel.perf.stage
                            role: "small"
                            color: Theme.textMuted
                        }
                        ProgressBar {
                            width: parent.width
                            value: perfPanel.perf.progress
                        }
                    }
                    Button {
                        id: cancelBench
                        visible: perfPanel.perf.benchmarking
                        anchors.right: parent.right
                        variant: "ghost"
                        text: qsTr("Cancel")
                        onClicked: perfPanel.perf.cancelBenchmark()
                    }
                }
            }

            // Notes
            InstancePanel {
                id: notesPanel
                width: parent.width
                title: qsTr("Notes")
                iconName: "notebook-pen"
                trailing: Label {
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: 4
                    text: qsTr("Saved")
                    role: "small"
                    color: Theme.textDim
                    opacity: savedFade.running ? 1 : 0

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.slow }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: Math.max(92, notes.contentHeight + 20)
                    radius: Theme.radius
                    color: notes.activeFocus ? Theme.window : Theme.raised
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
                        text: qsTr("Server address, a to-do list, anything worth remembering about this instance.")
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
