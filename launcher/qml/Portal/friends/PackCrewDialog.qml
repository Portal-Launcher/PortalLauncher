import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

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

    signal navigate(string page, var args)

    readonly property var pack: share.length > 0 && Crew.revision >= 0 ? Crew.of(share) : ({ waiting: [], history: [], tests: [], people: [], owner: {} })
    readonly property var shared: share.length > 0 ? Sharing.byId(share) : null
    readonly property string instanceId: shared ? shared.instanceId : ""
    readonly property bool owner: pack.mine === true
    readonly property bool inside: pack.inside === true
    readonly property var job: Crew.work
    readonly property bool here: job.share === share && job.phase.length > 0 && !job.test
    readonly property bool jobRuns: job.phase.length > 0 && ["failed", "done", "trouble"].indexOf(job.phase) < 0
    readonly property int ownChanges: owner && shared ? shared.changeCount : 0
    readonly property var chosen: {
        const out = []
        if (mineNow)
            for (let i = 0; i < mineNow.changes.length; i++)
                if (leftOut.indexOf(i) < 0)
                    out.push(i)
        return out
    }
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
        filter = ""
        why.text = ""
        testName.text = ""
        Crew.look(id)
        if (!opened)
            open()
        if (!owner && inside)
            Crew.compare(instanceId)
    }
    function said(change) {
        return (change.kind === "added" ? qsTr("added %1") : change.kind === "removed" ? qsTr("took out %1") : qsTr("changed %1")).arg(change.name)
    }
    // "Mia added Sodium and took out Iris"
    function sentence(set) {
        const parts = set.items.filter(i => i.state === "in").map(said)
        const who = set.me ? qsTr("You") : set.by.length > 0 ? set.by : qsTr("Somebody")
        if (parts.length === 0)
            return set.items.some(i => i.state === "no") ? qsTr("%1's suggestion was left out").arg(who) : qsTr("%1 took a suggestion back").arg(who)
        const shown = parts.length > 3 ? parts.slice(0, 3).concat([qsTr("%1 more").arg(parts.length - 3)]) : parts
        return who + " " + (shown.length === 1 ? shown[0] : qsTr("%1 and %2").arg(shown.slice(0, -1).join(", ")).arg(shown[shown.length - 1]))
    }

    objectName: "packCrewDialog"
    width: Math.min(640, roomWide - 48)
    title: pack.name ? qsTr("Looking after %1").arg(pack.name) : ""
    subtitle: owner ? (pack.people.length === 0 ? qsTr("Friends you choose can suggest changes to this pack. Nothing goes in until you say yes.") : qsTr("Your friends suggest, you say yes, and everybody gets a new version."))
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
        function onTold(share, what, problem) {
            if (share !== dialog.share)
                return
            dialog.working = false
            dialog.problem = problem
            if (problem.length > 0)
                return
            if (what === "suggest") {
                why.text = ""
                if (dialog.inside && !dialog.owner)
                    Crew.compare(dialog.instanceId)
            } else if (what === "test") {
                testName.text = ""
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
                Row {
                    visible: dialog.job.phase === "trouble"
                    spacing: 8

                    Button {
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

            // What is different in one's own instance, for whoever looks after the pack and isn't its owner.
            Column {
                visible: dialog.inside && !dialog.owner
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
                    text: !dialog.mineNow ? "" : dialog.mineNow.failed ? dialog.mineNow.failed : dialog.mineNow.sent > 0 ? qsTr("What you changed is on its way to %1.").arg(dialog.pack.owner.name) : qsTr("Nothing yet. Add, update or switch off a mod in this instance, then come back.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    visible: dialog.mineNow !== null && dialog.mineNow.behind === true
                    width: parent.width
                    text: qsTr("A newer version of the pack is waiting for you. Get that first, so you suggest changes to what everybody has.")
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
                        placeholderText: qsTr("Why? Your friend reads this first")
                    }
                    Button {
                        id: suggest
                        objectName: "crewSuggest"
                        anchors.right: parent.right
                        variant: "primary"
                        busy: dialog.working
                        enabled: dialog.chosen.length > 0
                        text: Format.count(dialog.chosen.length, qsTr("Suggest 1 change"), qsTr("Suggest %1 changes"))
                        onClicked: {
                            dialog.working = true
                            Crew.suggest(dialog.instanceId, dialog.chosen, why.text)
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
                        visible: dialog.owner && dialog.pack.waiting.length > 1
                        anchors.right: parent.right
                        size: "sm"
                        variant: "primary"
                        enabled: !dialog.jobRuns
                        text: qsTr("Take in all %1").arg(dialog.pack.open)
                        onClicked: Crew.take(dialog.share, dialog.pack.waiting.map(s => ({ n: s.n, items: s.items.filter(i => i.state === "waiting").map(i => i.index) })))
                    }
                }
                // Nobody should find out afterwards that something half done went out with it.
                Label {
                    visible: dialog.ownChanges > 0
                    width: parent.width
                    text: Format.count(dialog.ownChanges, qsTr("You changed something here yourself. It goes out in the same version."), qsTr("You changed %1 things here yourself. They go out in the same version."))
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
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
                            width: parent.width - x - when.width - 12
                            text: dialog.sentence(past.modelData)
                            color: past.modelData.version > 0 ? Theme.text : Theme.textMuted
                            wrapMode: Text.WordWrap
                            maximumLineCount: 3
                        }
                        Label {
                            id: when
                            anchors.right: parent.right
                            y: 7
                            text: Format.ago(past.modelData.at)
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
            }

            Label {
                visible: dialog.pack.waiting.length === 0 && dialog.pack.history.length === 0 && (dialog.owner || !dialog.inside)
                width: parent.width
                text: dialog.owner && dialog.pack.people.length === 0 ? qsTr("Choose a friend under People, and what they suggest shows up here.") : qsTr("Nothing has changed since you look after it together. From now on every version says who changed what.")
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
                    enabled: testName.text.trim().length > 0
                    onClicked: {
                        if (testName.text.trim().length === 0 || dialog.working)
                            return
                        dialog.working = true
                        Crew.startTest(dialog.share, testName.text)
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
                            text: (test.modelData.me ? qsTr("Started by you, %1") : test.modelData.by.length > 0 ? qsTr("Started by %1, %2").arg(test.modelData.by) : qsTr("Started %1")).arg(Format.ago(test.modelData.at))
                            role: "small"
                            color: Theme.textDim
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
                            visible: test.modelData.items.length === 0
                            width: parent.width
                            text: qsTr("The same as version %1 so far.").arg(test.modelData.base)
                            role: "small"
                            color: Theme.textMuted
                        }
                        Row {
                            anchors.right: parent.right
                            spacing: 8

                            Button {
                                visible: test.modelData.mayEnd
                                size: "sm"
                                variant: "ghost"
                                text: qsTr("Drop it")
                                tip: qsTr("The test ends. Instances made for it stay until they are deleted.")
                                onClicked: Crew.dropTest(dialog.share, test.modelData.id)
                            }
                            Button {
                                visible: test.modelData.mayEnd && test.modelData.items.length > 0
                                size: "sm"
                                variant: "ghost"
                                text: dialog.owner ? qsTr("Put it in the pack") : qsTr("Suggest it for the pack")
                                onClicked: {
                                    dialog.tab = "changes"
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
            Repeater {
                model: dialog.people
                Item {
                    id: person
                    required property var modelData
                    width: parent.width
                    height: 48

                    FriendAvatar {
                        anchors.verticalCenter: parent.verticalCenter
                        size: 32
                        name: person.modelData.name
                        minecraftUuid: person.modelData.uuid
                        bust: person.modelData.uuid.length > 0
                        ringColor: Theme.surface
                    }
                    Label {
                        x: 44
                        width: parent.width - 44 - (may.visible ? may.width + 12 : 0) - (offer.visible ? offer.width + 14 : 0)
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
                    Switch {
                        id: may
                        objectName: "crewMay-" + person.modelData.id
                        visible: dialog.owner
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        checked: person.modelData.may === true
                        Accessible.name: qsTr("%1 may suggest changes").arg(person.modelData.name)
                        onToggled: {
                            if (checked)
                                Crew.let(dialog.share, person.modelData.id)
                            else
                                Crew.unlet(dialog.share, person.modelData.id)
                            checked = Qt.binding(() => person.modelData.may === true)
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

    foot: Label {
        visible: dialog.problem.length > 0
        width: parent ? parent.width : 0
        text: dialog.problem
        color: Theme.danger
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: Button {
        text: qsTr("Close")
        onClicked: dialog.close()
    }
}
