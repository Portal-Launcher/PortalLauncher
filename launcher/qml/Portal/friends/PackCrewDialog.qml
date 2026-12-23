import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Social.js" as Social

// A shared pack that friends look after together: what waits for the owner's yes, what became of the rest, test versions
// to try beside the pack, and who may suggest something. Somebody who only plays the pack sees the tests and what went
// into which version.
Dialog {
    id: dialog

    property string share: ""
    property string tab: "changes"
    property string problem: ""
    property bool working: false
    // What is different in one's own instance: { changes, unlisted, sent, behind, failed }, null until it was looked at.
    property var mineNow: null
    property var leftOut: []
    property string filter: ""
    // Things somebody else changed in the meantime, and the ones of these where one's own counts.
    property var clash: []
    property var mineCounts: []
    // The version to go back to, while that is being decided.
    property int backVersion: 0
    // The friend who is about to get the right to change the pack.
    property string trusting: ""
    // A new test for chosen friends only.
    property bool someOnly: false
    property var testers: []
    // The test about to be left.
    property string leaving: ""

    signal navigate(string page, var args)

    // Library.revision: a test that was left, or brought back with Undo, is an instance that went or came.
    readonly property var pack: share.length > 0 && Crew.revision >= 0 && Library.revision >= 0 ? Crew.of(share) : ({ waiting: [], history: [], tests: [], people: [], clashes: [], already: [], owner: {} })
    readonly property var shared: share.length > 0 ? Sharing.byId(share) : null
    readonly property string instanceId: shared ? shared.instanceId : ""
    readonly property bool owner: pack.mine === true
    readonly property bool inside: pack.inside === true
    // What this player changes goes to everybody without a yes.
    readonly property bool direct: !owner && pack.change === true
    readonly property var back: backVersion > 0 && Crew.revision >= 0 ? Crew.backTo(share, backVersion) : ({ ready: false, problem: "", changes: [], live: 0, loose: [] })
    // Versions there is something to go back to before the newest, each at its first line.
    readonly property var backRows: {
        const out = ({})
        const seen = []
        for (const set of pack.history)
            if (set.version > 0 && seen.indexOf(set.version) < 0) {
                if (seen.length > 0 || pack.live > 0)
                    out[set.n] = true
                seen.push(set.version)
            }
        return out
    }
    readonly property var job: Crew.work
    readonly property bool here: job.share === share && job.phase.length > 0 && !job.test
    readonly property bool jobRuns: job.phase.length > 0 && ["failed", "done", "trouble"].indexOf(job.phase) < 0
    readonly property int ownChanges: owner && shared ? shared.changeCount : 0
    // Going back got as far as the owner's own copy and no further.
    readonly property bool unsent: back.ready && ownChanges > 0 && back.changes.length === 0 && back.live === 0
    readonly property bool ending: owner && !jobRuns && pack.already.some(s => s.ending)
    readonly property var chosen: {
        const out = []
        if (mineNow)
            for (let i = 0; i < mineNow.changes.length; i++)
                if (leftOut.indexOf(i) < 0)
                    out.push(i)
        return out
    }
    readonly property var testFriends: visible && Crew.revision >= 0 ? Crew.friendsFor(share) : []
    readonly property var people: {
        if (!visible)
            return []
        Crew.revision
        const needle = filter.trim().toLowerCase()
        return owner ? Crew.friendsFor(share).filter(p => needle.length === 0 || p.name.toLowerCase().indexOf(needle) >= 0) : pack.people
    }

    function show(id, which) {
        share = id
        tab = which || "changes"
        problem = ""
        working = false
        mineNow = null
        leftOut = []
        friendSearch.text = ""
        clash = []
        mineCounts = []
        backVersion = 0
        trusting = ""
        someOnly = false
        testers = []
        leaving = ""
        why.text = ""
        testName.text = ""
        Crew.look(id)
        if (!opened)
            open()
        if (!owner && inside)
            lookAtMine()
    }
    // What was found before goes, and the buttons that send it: it is not what is different now.
    function lookAtMine() {
        mineNow = null
        Crew.compare(instanceId)
    }
    // Its owner let this player in while the window was open.
    onInsideChanged: if (opened && inside && pack.mine !== true) lookAtMine()
    // Two sets of the same words: in many languages the verb after "You" is not the one after a name.
    function said(change, me) {
        const words = me ? { added: qsTr("added %1", "after You: You added Sodium"), removed: qsTr("took out %1", "after You: You took out Sodium"), changed: qsTr("changed %1", "after You: You changed Sodium") }
                         : { added: qsTr("added %1", "after a name: Mia added Sodium"), removed: qsTr("took out %1", "after a name: Mia took out Sodium"), changed: qsTr("changed %1", "after a name: Mia changed Sodium") }
        return (words[change.kind] || words.changed).arg(change.name)
    }
    // "Mia added Sodium and took out Iris"
    function sentence(set) {
        if (set.unnoted === true)
            return qsTr("What changed in it was not written down")
        const parts = set.items.filter(i => i.state === "in" || i.state === "live").map(i => said(i, set.me === true))
        const who = set.me ? qsTr("You") : set.by.length > 0 ? set.by : qsTr("Somebody")
        if (set.back > 0)
            return set.me ? qsTr("You went back to version %1").arg(set.back) : qsTr("%1 went back to version %2").arg(who).arg(set.back)
        if (parts.length === 0 && set.items.some(i => i.counted))
            return set.me ? qsTr("Your change was taken out") : qsTr("%1's change was taken out").arg(who)
        if (parts.length === 0)
            return set.items.some(i => i.state === "no") ? (set.me ? qsTr("Your suggestion was left out") : qsTr("%1's suggestion was left out").arg(who)) : qsTr("%1 took a suggestion back").arg(who)
        const shown = parts.length > 3 ? parts.slice(0, 3).concat([qsTr("%1 more").arg(parts.length - 3)]) : parts
        const done = shown.length === 1 ? shown[0] : qsTr("%1 and %2").arg(shown.slice(0, -1).join(", ")).arg(shown[shown.length - 1])
        return qsTr("%1 %2", "who, and what they did: Mia added Sodium").arg(who).arg(done)
    }

    objectName: "packCrewDialog"
    width: Math.min(640, roomWide - 48)
    title: !pack.name ? "" : owner || inside ? qsTr("Looking after %1").arg(pack.name) : pack.name
    subtitle: owner ? (pack.people.length === 0 ? qsTr("Friends you choose can suggest changes to this pack. Nothing goes in until you say yes.") : pack.people.some(p => p.change) ? qsTr("Everything your friends do to this pack is here, and you can undo it.") : qsTr("Your friends suggest, you say yes, and everybody gets a new version."))
            : direct ? qsTr("Change the pack in your own instance, then send it. Everybody gets it the next time they play, with your name on it.")
            : inside ? qsTr("Change the pack in your own instance, then suggest what you changed. %1 says yes, and everybody gets it.").arg(pack.owner.name || qsTr("Its owner"))
            : qsTr("What changed in this pack, and tests of it that you can try.")

    onClosed: {
        Crew.dismiss()
        share = ""
    }

    Connections {
        target: Crew
        enabled: dialog.share.length > 0
        function onCompared(instanceId, what) {
            if (instanceId === dialog.instanceId) {
                dialog.mineNow = what
                dialog.leftOut = []
            }
        }
        function onClashed(share, about) {
            if (share !== dialog.share)
                return
            dialog.working = false
            dialog.problem = ""
            dialog.tab = "changes"
            dialog.clash = about
            dialog.mineCounts = []
        }
        function onTold(share, what, problem) {
            if (share !== dialog.share)
                return
            dialog.working = false
            dialog.problem = problem
            if (problem.length > 0)
                return
            if (what === "suggest" || what === "change") {
                why.text = ""
                dialog.clash = []
                dialog.backVersion = 0
                if (dialog.inside && !dialog.owner)
                    dialog.lookAtMine()
            } else if (what === "test") {
                testName.text = ""
                dialog.someOnly = false
                dialog.testers = []
            } else if (what === "end") {
                dialog.close()
            }
        }
    }

    Column {
        width: parent ? parent.width : 0
        spacing: 16

        Tabs {
            objectName: "crewTabs"
            width: parent.width
            current: dialog.tab
            tabs: [
                { key: "changes", label: qsTr("Changes"), icon: "history", count: dialog.pack.open > 0 ? dialog.pack.open : undefined },
                { key: "tests", label: qsTr("Tests"), icon: "flask-conical", count: dialog.pack.tests.length > 0 ? dialog.pack.tests.length : undefined }
            ].concat(dialog.inside ? [{ key: "people", label: qsTr("People"), icon: "users", count: dialog.pack.people.length > 0 ? dialog.pack.people.length : undefined }] : [])
            onPicked: key => dialog.tab = key
        }

        // What is being done right now, over all three: it goes on when the window is closed.
        Rectangle {
            visible: dialog.here
            width: parent.width
            height: jobColumn.height + 24
            radius: Theme.radiusLg
            color: dialog.job.phase === "failed" || dialog.job.phase === "trouble" ? Theme.alpha(Theme.warning, 0.1) : Theme.accentWash

            Column {
                id: jobColumn
                x: 14
                y: 12
                width: parent.width - 28
                spacing: 8

                Label {
                    width: parent.width
                    role: "strong"
                    wrapMode: Text.WordWrap
                    text: dialog.job.phase === "done" ? qsTr("Everybody gets it the next time they play")
                        : dialog.job.phase === "failed" ? qsTr("That didn't work")
                        : dialog.job.phase === "trouble" && dialog.job.unchecked ? qsTr("Whether the pack still starts with this could not be checked, so your friends don't have it yet")
                        : dialog.job.phase === "trouble" ? qsTr("The pack would not start like this, so your friends don't have it yet")
                        : dialog.job.stage.length > 0 ? dialog.job.stage : qsTr("Putting it in")
                }
                ProgressBar {
                    visible: dialog.jobRuns
                    width: parent.width
                    height: 4
                    value: dialog.job.progress
                }
                Label {
                    visible: text.length > 0
                    width: parent.width
                    text: dialog.job.phase === "failed" ? dialog.job.problem : dialog.job.phase === "trouble" ? dialog.job.troubles.slice(0, 4).join("\n") : ""
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Button {
                    objectName: "crewSendAgain"
                    visible: dialog.job.phase === "failed" && dialog.job.again === true
                    size: "sm"
                    text: qsTr("Send it again")
                    onClicked: Crew.sendAgain()
                }
                Row {
                    visible: dialog.job.phase === "trouble"
                    spacing: 8

                    Button {
                        visible: !dialog.job.unchecked
                        size: "sm"
                        text: qsTr("Put it right")
                        onClicked: {
                            const id = dialog.instanceId
                            dialog.close()
                            dialog.navigate("instance", { id: id })
                        }
                    }
                    Button {
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Send it anyway")
                        onClicked: Crew.sendAnyway()
                    }
                }
            }
        }

        // ---- Changes
        Column {
            visible: dialog.tab === "changes"
            width: parent.width
            spacing: 16

            // Somebody was quicker with the same thing. Nothing is sent until it is settled whose counts.
            Rectangle {
                visible: dialog.clash.length > 0
                width: parent.width
                height: clashColumn.height + 28
                radius: Theme.radiusLg
                color: Theme.alpha(Theme.warning, 0.1)

                Column {
                    id: clashColumn
                    x: 14
                    y: 14
                    width: parent.width - 28
                    spacing: 12

                    Label {
                        width: parent.width
                        text: qsTr("Somebody changed the same thing meanwhile. Whose should count?")
                        role: "strong"
                        wrapMode: Text.WordWrap
                    }
                    Repeater {
                        model: dialog.clash
                        Column {
                            id: against
                            required property var modelData
                            readonly property bool mine: dialog.mineCounts.indexOf(modelData.index) >= 0
                            width: parent.width
                            spacing: 4

                            Segmented {
                                objectName: "crewClash-" + against.modelData.index
                                value: against.mine ? "mine" : "theirs"
                                options: [{ value: "theirs", label: against.modelData.by }, { value: "mine", label: qsTr("Mine") }]
                                onPicked: value => dialog.mineCounts = value === "mine" ? dialog.mineCounts.concat([against.modelData.index]) : dialog.mineCounts.filter(i => i !== against.modelData.index)
                            }
                            PackChangeRow {
                                width: parent.width
                                change: against.mine ? against.modelData.mine : against.modelData.theirs
                            }
                        }
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8

                        Button {
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Not now")
                            onClicked: dialog.clash = []
                        }
                        Button {
                            objectName: "crewSettle"
                            size: "sm"
                            variant: "primary"
                            busy: dialog.working
                            text: qsTr("Do it like this")
                            onClicked: {
                                dialog.working = true
                                Crew.settle(dialog.mineCounts)
                            }
                        }
                    }
                }
            }

            // Going back to an earlier version: what that does is shown before it is done.
            Rectangle {
                visible: dialog.backVersion > 0
                width: parent.width
                height: backColumn.height + 28
                radius: Theme.radiusLg
                color: Theme.window
                border.width: 1
                border.color: Theme.line

                Column {
                    id: backColumn
                    x: 14
                    y: 14
                    width: parent.width - 28
                    spacing: 10

                    Label {
                        width: parent.width
                        text: qsTr("Back to version %1").arg(dialog.backVersion)
                        role: "title"
                    }
                    Label {
                        width: parent.width
                        text: dialog.back.problem.length > 0 ? dialog.back.problem
                            : !dialog.back.ready ? qsTr("Looking at that version")
                            : dialog.back.changes.length === 0 && dialog.back.live === 0 ? (dialog.unsent ? qsTr("Your own copy is like that already, but it has not gone out to your friends.") : qsTr("The pack is like that already."))
                            : dialog.owner ? qsTr("These changes go out as a new version, so this can be undone the same way. Worlds and settings stay as they are.")
                            : dialog.direct ? qsTr("Everybody gets these changes the next time they play. Worlds and settings stay as they are.")
                            : qsTr("This goes to %1 as a suggestion.").arg(dialog.pack.owner.name || qsTr("the owner"))
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Column {
                        width: parent.width
                        Repeater {
                            model: dialog.back.changes
                            PackChangeRow {
                                required property var modelData
                                width: parent.width
                                change: modelData
                            }
                        }
                    }
                    Label {
                        visible: dialog.back.live > 0 && dialog.back.problem.length === 0
                        width: parent.width
                        text: qsTr("%Ln changes your friends made since are taken out too.", "", dialog.back.live)
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: dialog.back.ready && dialog.ownChanges > 0
                        width: parent.width
                        text: qsTr("You changed something here that has not gone out yet. Mods go back too. Settings, and files that are not on Modrinth, go out with this version.")
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: dialog.back.loose.length > 0
                        width: parent.width
                        text: qsTr("That version also had files that are not on Modrinth. Portal can't bring them back: %1").arg(dialog.back.loose.slice(0, 8).join(", "))
                        role: "small"
                        color: Theme.warning
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: dialog.back.ready && dialog.ownChanges === 0 && dialog.back.loose.length === 0
                        width: parent.width
                        text: qsTr("Files that are not on Modrinth are not part of this.")
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8

                        Button {
                            objectName: "crewCancelBack"
                            size: "sm"
                            variant: "ghost"
                            text: dialog.back.problem.length > 0 ? qsTr("OK") : qsTr("Cancel")
                            onClicked: dialog.backVersion = 0
                        }
                        Button {
                            objectName: "crewGoBack"
                            visible: dialog.back.problem.length === 0
                            size: "sm"
                            variant: "primary"
                            busy: dialog.working
                            enabled: dialog.back.ready && !dialog.jobRuns && (dialog.back.changes.length > 0 || dialog.back.live > 0 || dialog.unsent)
                            text: dialog.unsent ? qsTr("Send it to everybody") : dialog.owner || dialog.direct ? qsTr("Go back") : qsTr("Suggest it")
                            onClicked: {
                                const version = dialog.backVersion
                                if (dialog.owner)
                                    dialog.backVersion = 0
                                else
                                    dialog.working = true
                                Crew.goBack(dialog.share, version)
                            }
                        }
                    }
                }
            }

            // What is different in one's own instance, for whoever looks after the pack and isn't its owner.
            Column {
                visible: dialog.inside && !dialog.owner && dialog.clash.length === 0
                width: parent.width
                spacing: 8

                Label {
                    text: qsTr("Different in your instance")
                    role: "title"
                }
                Row {
                    visible: dialog.mineNow === null
                    spacing: 8
                    Spinner {
                        size: 16
                        running: parent.visible
                    }
                    Label {
                        text: qsTr("Looking at your files")
                        color: Theme.textMuted
                    }
                }
                Label {
                    visible: dialog.mineNow !== null && dialog.mineNow.changes.length === 0
                    width: parent.width
                    text: !dialog.mineNow ? "" : dialog.mineNow.failed ? dialog.mineNow.failed : dialog.mineNow.sent > 0 ? (dialog.direct ? qsTr("Everybody has what you changed.") : qsTr("What you changed is on its way to %1.").arg(dialog.pack.owner.name)) : qsTr("Nothing yet. Add, update or switch off a mod in this instance, then come back.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    visible: dialog.mineNow !== null && dialog.mineNow.behind === true
                    width: parent.width
                    text: qsTr("A newer version of the pack is waiting for you. Get that first, so your changes are to what everybody has.")
                    role: "small"
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Column {
                    width: parent.width
                    Repeater {
                        model: dialog.mineNow ? dialog.mineNow.changes : []
                        PackChangeRow {
                            required property var modelData
                            required property int index
                            width: parent.width
                            change: modelData
                            pickable: true
                            picked: dialog.leftOut.indexOf(index) < 0
                            onPickRequested: on => dialog.leftOut = on ? dialog.leftOut.filter(i => i !== index) : dialog.leftOut.concat([index])
                        }
                    }
                }
                Label {
                    visible: dialog.mineNow !== null && dialog.mineNow.unlisted.length > 0
                    width: parent.width
                    text: dialog.mineNow ? qsTr("Not on Modrinth, so only the owner can add it: %1").arg(dialog.mineNow.unlisted.slice(0, 6).join(", ")) : ""
                    role: "small"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Item {
                    visible: dialog.mineNow !== null && dialog.mineNow.changes.length > 0
                    width: parent.width
                    height: Theme.controlHeight

                    TextField {
                        id: why
                        objectName: "crewWhy"
                        anchors.left: parent.left
                        anchors.right: suggest.left
                        anchors.rightMargin: 8
                        maximumLength: 200
                        placeholderText: dialog.direct ? qsTr("Why? Everybody can read this") : qsTr("Why? Your friend reads this first")
                    }
                    Button {
                        id: suggest
                        objectName: "crewSuggest"
                        anchors.right: parent.right
                        variant: "primary"
                        busy: dialog.working
                        enabled: dialog.chosen.length > 0 && !(dialog.direct && dialog.mineNow !== null && dialog.mineNow.behind === true)
                        text: dialog.direct ? qsTr("Send %Ln changes", "", dialog.chosen.length) : qsTr("Suggest %Ln changes", "", dialog.chosen.length)
                        onClicked: {
                            dialog.working = true
                            if (dialog.direct)
                                Crew.change(dialog.instanceId, dialog.chosen, why.text)
                            else
                                Crew.suggest(dialog.instanceId, dialog.chosen, why.text)
                        }
                    }
                }
                Button {
                    objectName: "crewAskFirst"
                    visible: dialog.direct && dialog.mineNow !== null && dialog.mineNow.changes.length > 0
                    anchors.right: parent.right
                    size: "sm"
                    variant: "ghost"
                    enabled: dialog.chosen.length > 0 && !dialog.working
                    text: qsTr("Ask %1 first").arg(dialog.pack.owner.name || qsTr("the owner"))
                    onClicked: {
                        dialog.working = true
                        Crew.suggest(dialog.instanceId, dialog.chosen, why.text)
                    }
                }
            }

            // Nobody should find out afterwards that something half done went out with it.
            Label {
                visible: dialog.owner && dialog.ownChanges > 0 && dialog.pack.already.length + dialog.pack.waiting.length + dialog.pack.clashes.length > 0
                width: parent.width
                text: qsTr("You changed %Ln things here yourself. They go out in the same version as what you take in.", "", dialog.ownChanges)
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }

            // What friends sent to everybody and no version holds yet.
            Column {
                visible: dialog.pack.already.length > 0
                width: parent.width
                spacing: 10

                Item {
                    width: parent.width
                    height: 28

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Everybody has these")
                        role: "title"
                    }
                    Button {
                        objectName: "crewTakeLive"
                        visible: dialog.owner
                        anchors.right: parent.right
                        size: "sm"
                        enabled: !dialog.jobRuns
                        text: qsTr("Make it a version")
                        onClicked: Crew.takeLive(dialog.share)
                    }
                }
                Label {
                    visible: dialog.owner
                    width: parent.width
                    text: qsTr("Your own copy doesn't have them yet. Making it a version puts them there too.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    visible: dialog.ending
                    width: parent.width
                    text: qsTr("You started going back to an earlier version, and that has not gone out yet. Once your next version is out, nobody has these any more.")
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Button {
                    objectName: "crewKeepLive"
                    visible: dialog.ending
                    size: "sm"
                    text: qsTr("Keep them")
                    onClicked: Crew.keepLive(dialog.share)
                }
                Repeater {
                    model: dialog.pack.already
                    PackChangeSet {
                        required property var modelData
                        width: parent.width
                        entry: modelData
                        owner: dialog.owner
                        busy: dialog.jobRuns
                        onTakenBack: n => Crew.takeBack(dialog.share, n)
                    }
                }
            }

            // Two friends want different things of the same mod.
            Repeater {
                model: dialog.owner ? dialog.pack.clashes : []
                Rectangle {
                    id: rivals
                    required property var modelData
                    width: parent.width
                    height: rivalColumn.height + 28
                    radius: Theme.radiusLg
                    color: Theme.alpha(Theme.warning, 0.1)

                    Column {
                        id: rivalColumn
                        x: 14
                        y: 14
                        width: parent.width - 28
                        spacing: 8

                        Label {
                            width: parent.width
                            text: qsTr("Your friends want different things for %1").arg(rivals.modelData.name)
                            role: "strong"
                            wrapMode: Text.WordWrap
                        }
                        Repeater {
                            model: rivals.modelData.choices
                            Item {
                                id: rival
                                required property var modelData
                                width: parent.width
                                height: 56

                                Label {
                                    id: rivalName
                                    text: rival.modelData.by.length > 0 ? rival.modelData.by : qsTr("Somebody who has left")
                                    role: "small"
                                    color: Theme.textMuted
                                }
                                PackChangeRow {
                                    anchors.top: rivalName.bottom
                                    anchors.left: parent.left
                                    anchors.right: rivalTake.left
                                    anchors.rightMargin: 12
                                    change: rival.modelData.change
                                }
                                Button {
                                    id: rivalTake
                                    objectName: "crewChoose-" + rival.modelData.n
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: "sm"
                                    enabled: !dialog.jobRuns
                                    text: qsTr("Take this one")
                                    tip: qsTr("The others are left out")
                                    onClicked: Crew.choose(dialog.share, rival.modelData.n, rival.modelData.index)
                                }
                            }
                        }
                    }
                }
            }

            Column {
                visible: dialog.pack.waiting.length > 0
                width: parent.width
                spacing: 10

                Item {
                    width: parent.width
                    height: 28

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: dialog.owner ? qsTr("Waiting for your yes") : qsTr("Waiting for %1").arg(dialog.pack.owner.name || qsTr("the owner"))
                        role: "title"
                    }
                    Button {
                        objectName: "crewTakeAll"
                        visible: dialog.owner && dialog.pack.waiting.length > 1 && dialog.pack.clashes.length === 0
                        anchors.right: parent.right
                        size: "sm"
                        variant: "primary"
                        enabled: !dialog.jobRuns
                        text: qsTr("Take in all %1").arg(dialog.pack.open)
                        onClicked: Crew.take(dialog.share, dialog.pack.waiting.map(s => ({ n: s.n, items: s.items.filter(i => i.state === "waiting").map(i => i.index) })))
                    }
                }
                Repeater {
                    model: dialog.pack.waiting
                    PackChangeSet {
                        required property var modelData
                        width: parent.width
                        entry: modelData
                        owner: dialog.owner
                        busy: dialog.jobRuns
                        onTaken: (n, items) => Crew.take(dialog.share, [{ n: n, items: items }])
                        onDeclined: (n, items) => Crew.decline(dialog.share, [{ n: n, items: items }])
                        onTakenBack: n => Crew.takeBack(dialog.share, n)
                    }
                }
            }

            Column {
                visible: dialog.pack.history.length > 0
                width: parent.width
                spacing: 2

                Label {
                    text: qsTr("What changed")
                    role: "title"
                    bottomPadding: 6
                }
                Repeater {
                    model: dialog.pack.history
                    Item {
                        id: past
                        required property var modelData
                        width: parent.width
                        height: Math.max(34, words.height + 14)

                        Label {
                            y: 7
                            width: 84
                            text: past.modelData.version > 0 ? qsTr("Version %1").arg(past.modelData.version) : ""
                            role: "small"
                            color: Theme.textDim
                            tabular: true
                        }
                        Label {
                            id: words
                            x: 92
                            y: 7
                            width: parent.width - x - when.width - 12 - (goBack.visible ? goBack.width + 6 : 0)
                            text: dialog.sentence(past.modelData)
                            color: past.modelData.version > 0 && past.modelData.unnoted !== true ? Theme.text : Theme.textMuted
                            wrapMode: Text.WordWrap
                            maximumLineCount: 3
                        }
                        Button {
                            id: goBack
                            objectName: "crewBackTo-" + past.modelData.version
                            visible: dialog.inside && dialog.backRows[past.modelData.n] === true
                            anchors.right: when.left
                            anchors.rightMargin: 6
                            y: 2
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Go back")
                            Accessible.name: qsTr("Go back to version %1").arg(past.modelData.version)
                            onClicked: {
                                dialog.backVersion = past.modelData.version
                                Crew.planBack(dialog.share, past.modelData.version)
                            }
                        }
                        Label {
                            id: when
                            anchors.right: parent.right
                            y: 7
                            text: past.modelData.at > 0 ? Format.ago(past.modelData.at) : ""
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
            }

            Label {
                visible: dialog.pack.waiting.length === 0 && dialog.pack.history.length === 0 && dialog.pack.already.length === 0 && (dialog.owner || !dialog.inside)
                width: parent.width
                text: dialog.owner && dialog.pack.people.length === 0 ? qsTr("Choose a friend under People, and what they suggest shows up here.") : qsTr("Nothing has changed since you started looking after it together. From now on every version says who changed what.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }

        // ---- Tests
        Column {
            visible: dialog.tab === "tests"
            width: parent.width
            spacing: 12

            Label {
                width: parent.width
                text: qsTr("A test is an instance of its own beside the pack, with your settings and without your worlds. Only those who press Try it get it.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Item {
                visible: dialog.inside
                width: parent.width
                height: Theme.controlHeight

                TextField {
                    id: testName
                    objectName: "crewTestName"
                    anchors.left: parent.left
                    anchors.right: startTest.left
                    anchors.rightMargin: 8
                    maximumLength: 60
                    placeholderText: qsTr("What do you want to try?")
                    onAccepted: startTest.clicked()
                }
                Button {
                    id: startTest
                    objectName: "crewStartTest"
                    anchors.right: parent.right
                    iconName: "flask-conical"
                    text: qsTr("Start a test")
                    busy: dialog.working
                    enabled: testName.text.trim().length > 0 && (!dialog.someOnly || dialog.testers.length > 0)
                    onClicked: {
                        if (!enabled || dialog.working)
                            return
                        dialog.working = true
                        Crew.startTest(dialog.share, testName.text, dialog.someOnly ? dialog.testers : [])
                    }
                }
            }
            Column {
                visible: dialog.inside && testName.text.trim().length > 0 && dialog.testFriends.length > 0
                width: parent.width
                spacing: 6

                Segmented {
                    objectName: "crewTestFor"
                    value: dialog.someOnly ? "some" : "all"
                    options: [{ value: "all", label: qsTr("Everybody can try it") }, { value: "some", label: qsTr("Only friends I choose") }]
                    onPicked: value => dialog.someOnly = value === "some"
                }
                Repeater {
                    model: dialog.someOnly ? dialog.testFriends : []
                    CheckBox {
                        required property var modelData
                        objectName: "crewTester-" + modelData.id
                        width: parent.width
                        text: modelData.name
                        checked: dialog.testers.indexOf(modelData.id) >= 0
                        onToggled: {
                            const id = modelData.id
                            dialog.testers = checked ? dialog.testers.concat([id]) : dialog.testers.filter(t => t !== id)
                            checked = Qt.binding(() => dialog.testers.indexOf(id) >= 0)
                        }
                    }
                }
            }
            // The pack itself tells its players where the tests are, so it has to go out once.
            Label {
                visible: dialog.owner && dialog.pack.unsent === true && dialog.pack.tests.length > 0
                width: parent.width
                text: qsTr("Those who only play the pack see its tests from its next version on.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Repeater {
                model: dialog.pack.tests
                Rectangle {
                    id: test
                    required property var modelData
                    width: parent.width
                    height: testColumn.height + 28
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Column {
                        id: testColumn
                        x: 14
                        y: 14
                        width: parent.width - 28
                        spacing: 8

                        Label {
                            width: parent.width
                            text: test.modelData.name
                            role: "title"
                        }
                        Label {
                            width: parent.width
                            text: (test.modelData.me ? qsTr("Started by you, %1") : test.modelData.by.length > 0 ? qsTr("Started by %1, %2").arg(test.modelData.by) : qsTr("Started %1")).arg(Social.ago(test.modelData.at)) + (test.modelData.only > 0 ? ". " + qsTr("For %Ln friends only", "", test.modelData.only) : "")
                            role: "small"
                            color: Theme.textDim
                        }
                        // Not all of it has to be from whoever started it.
                        Label {
                            visible: test.modelData.others.length > 0
                            width: parent.width
                            text: qsTr("With changes from %1").arg(test.modelData.others.join(", "))
                            role: "small"
                            color: Theme.textDim
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                        Column {
                            width: parent.width
                            Repeater {
                                model: test.modelData.items
                                PackChangeRow {
                                    required property var modelData
                                    width: parent.width
                                    change: modelData
                                }
                            }
                        }
                        Label {
                            visible: test.modelData.items.length > 0 && dialog.shared !== null && test.modelData.base < dialog.shared.version
                            width: parent.width
                            text: dialog.shared ? qsTr("Began with version %1. The pack is at version %2 now, and a new test instance starts from that.").arg(test.modelData.base).arg(dialog.shared.version) : ""
                            role: "small"
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                        Label {
                            visible: test.modelData.items.length === 0
                            width: parent.width
                            text: qsTr("The same as version %1 so far.").arg(test.modelData.base)
                            role: "small"
                            color: Theme.textMuted
                        }
                        Label {
                            visible: dialog.leaving === test.modelData.id
                            width: parent.width
                            text: qsTr("Your test instance goes to the bin with the worlds you made in it. The pack and its worlds stay as they are.")
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            elide: Text.ElideNone
                        }
                        Row {
                            visible: dialog.leaving === test.modelData.id
                            anchors.right: parent.right
                            spacing: 8

                            Button {
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Stay in it")
                                onClicked: dialog.leaving = ""
                            }
                            Button {
                                objectName: "crewLeaveNow"
                                size: "sm"
                                text: qsTr("Leave the test")
                                onClicked: {
                                    const item = Library.byId(test.modelData.instanceId)
                                    dialog.leaving = ""
                                    if (item)
                                        Library.remove(item)
                                }
                            }
                        }
                        Row {
                            visible: dialog.leaving !== test.modelData.id
                            anchors.right: parent.right
                            spacing: 8

                            Button {
                                objectName: "crewLeave-" + test.modelData.id
                                visible: test.modelData.instanceId.length > 0
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Leave")
                                onClicked: dialog.leaving = test.modelData.id
                            }
                            Button {
                                objectName: "crewDrop-" + test.modelData.id
                                visible: test.modelData.mayEnd
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Drop it")
                                tip: qsTr("The test ends. Instances made for it stay until they are deleted.")
                                onClicked: Crew.dropTest(dialog.share, test.modelData.id)
                            }
                            Button {
                                objectName: "crewIntoPack-" + test.modelData.id
                                visible: test.modelData.mayEnd && test.modelData.items.length > 0
                                size: "sm"
                                variant: "ghost"
                                text: dialog.owner || dialog.direct ? qsTr("Put it in the pack") : qsTr("Suggest it for the pack")
                                onClicked: {
                                    dialog.tab = "changes"
                                    dialog.working = !dialog.owner
                                    Crew.testIntoPack(dialog.share, test.modelData.id)
                                }
                            }
                            Button {
                                objectName: "crewTry-" + test.modelData.id
                                size: "sm"
                                text: test.modelData.instanceId.length > 0 ? qsTr("Open") : qsTr("Try it")
                                onClicked: Crew.tryTest(dialog.share, test.modelData.id)
                            }
                        }
                    }
                }
            }
        }

        // ---- People
        Column {
            visible: dialog.tab === "people"
            width: parent.width
            spacing: 10

            SearchField {
                id: friendSearch
                visible: dialog.owner && (dialog.filter.length > 0 || dialog.people.length > 8)
                width: parent.width
                placeholderText: qsTr("Find a friend")
                onTextChanged: dialog.filter = text
            }
            Label {
                visible: dialog.people.length === 0
                width: parent.width
                text: dialog.filter.length > 0 ? qsTr("No friend of that name") : dialog.owner ? qsTr("Add friends on the Friends page first. Only they can look after a pack with you.") : qsTr("Nobody else yet.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            // Whose list counts for a pack is said by the pack itself, so it has to go out once.
            Label {
                visible: dialog.owner && dialog.pack.unsent === true && dialog.pack.people.length > 0
                width: parent.width
                text: qsTr("Those you chose find this in Portal once they have your next version of the pack.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Repeater {
                model: dialog.people
                Column {
                    id: person
                    required property var modelData
                    readonly property bool asked: dialog.trusting === modelData.id
                    width: parent.width

                    Item {
                        width: parent.width
                        height: 48

                        FriendAvatar {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 32
                            name: person.modelData.name
                            minecraftUuid: person.modelData.uuid
                            bust: person.modelData.uuid.length > 0
                        }
                        Label {
                            x: 44
                            width: parent.width - 44 - (may.visible ? may.width + 12 : theirRight.visible ? theirRight.width + 12 : 0) - (offer.visible ? offer.width + 14 : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            text: person.modelData.me ? qsTr("%1 (you)").arg(person.modelData.name) : person.modelData.name
                            role: "strong"
                        }
                        Button {
                            id: offer
                            visible: dialog.owner && person.modelData.may === true
                            anchors.right: may.left
                            anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Offer help")
                            tip: qsTr("Asks %1 to show you how the pack runs there").arg(person.modelData.name)
                            onClicked: HelpDesk.ask(person.modelData.id, dialog.share, dialog.pack.name || dialog.shared.name)
                        }
                        Select {
                            id: may
                            objectName: "crewMay-" + person.modelData.id
                            readonly property int now: person.modelData.change === true ? 2 : person.modelData.may === true ? 1 : 0
                            visible: dialog.owner
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            width: 150
                            model: [qsTr("Only plays"), qsTr("Can suggest"), qsTr("Can change it")]
                            currentIndex: now
                            Accessible.name: qsTr("What %1 can do").arg(person.modelData.name)
                            onActivated: index => {
                                dialog.trusting = index === 2 && now !== 2 ? person.modelData.id : ""
                                if (index === 1 && now !== 1)
                                    Crew.let(dialog.share, person.modelData.id, false)
                                else if (index === 0 && now !== 0)
                                    Crew.unlet(dialog.share, person.modelData.id)
                                // It shows what is so, and that comes back from the pack's list.
                                currentIndex = Qt.binding(() => now)
                            }
                        }
                        Label {
                            id: theirRight
                            visible: !dialog.owner
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: person.modelData.id === dialog.pack.owner.id ? qsTr("Owner") : person.modelData.change === true ? qsTr("Can change it") : qsTr("Can suggest")
                            color: Theme.textMuted
                        }
                    }
                    // A pack is programs on other people's PCs, so this right is given with that in sight.
                    Rectangle {
                        visible: person.asked
                        width: parent.width
                        height: trustColumn.height + 24
                        radius: Theme.radiusLg
                        color: Theme.window
                        border.width: 1
                        border.color: Theme.line

                        Column {
                            id: trustColumn
                            x: 14
                            y: 12
                            width: parent.width - 28
                            spacing: 10

                            Label {
                                width: parent.width
                                text: qsTr("%1 can then put mods from Modrinth on the PC of everybody who plays this pack, also while you are away. You hear about each change, and can undo it or take this back at any time.").arg(person.modelData.name)
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                            Row {
                                anchors.right: parent.right
                                spacing: 8

                                Button {
                                    size: "sm"
                                    variant: "ghost"
                                    text: qsTr("Cancel")
                                    onClicked: dialog.trusting = ""
                                }
                                Button {
                                    objectName: "crewTrust"
                                    size: "sm"
                                    variant: "primary"
                                    text: qsTr("Let %1 change it").arg(person.modelData.name)
                                    onClicked: {
                                        dialog.trusting = ""
                                        Crew.let(dialog.share, person.modelData.id, true)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Button {
                visible: !dialog.owner && dialog.inside
                size: "sm"
                variant: "ghost"
                text: qsTr("Stop looking after it")
                onClicked: Crew.end(dialog.share)
            }
        }
    }

    foot: Column {
        visible: dialog.problem.length > 0
        width: parent ? parent.width : 0
        spacing: 10

        Label {
            width: parent.width
            text: dialog.problem
            color: Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        // What stands in the way is a press away.
        Button {
            objectName: "crewSeeUpdate"
            visible: !dialog.owner && dialog.shared !== null && dialog.shared.updateAvailable
            size: "sm"
            text: qsTr("See the update")
            onClicked: {
                const pack = dialog.shared
                dialog.close()
                ShareFlow.showUpdate(pack)
            }
        }
    }

    actions: Button {
        text: qsTr("Close")
        onClicked: dialog.close()
    }
}
