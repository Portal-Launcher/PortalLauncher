import QtQuick
import Portal
import Portal.Backend
import "DiscoverUtil.js" as Util

// Updating an installed modpack: what changes, what is kept, the update with its
// progress, and the way back. The whole thing lives in one dialog so the owner
// can follow it from the first look to Roll back without losing their place.
Dialog {
    id: dialog

    property var hit: null
    property string versionId: ""
    property var plan: null
    property var job: null
    property string group: "updated"
    property bool askBack: false
    // The instance to start once the update is in, when the player chose "Update and play".
    property string playAfter: ""
    // What Play was given before the update was offered, so the game starts the way it was asked to.
    property var playTarget: ({})

    signal openInstanceRequested(string instanceId)

    onModeChanged: {
        if (mode === "updated" && playAfter.length > 0) {
            const inst = Library.byId(playAfter)
            const again = Object.assign({}, playTarget, { packChecked: true })
            playAfter = ""
            playTarget = {}
            close()
            if (inst)
                Library.launch(inst, again)
        } else if (mode === "failed") {
            playAfter = ""
            playTarget = {}
        }
    }

    // review, confirmBack, working, updated, rolledBack, failed
    readonly property string mode: {
        const j = job
        if (!j)
            return askBack ? "confirmBack" : "review"
        if (j.phase === "failed")
            return "failed"
        if (j.phase === "done")
            return j.kind === "rollback" ? "rolledBack" : "updated"
        return "working"
    }
    // The version that was asked for came out before the installed one, so this is no update.
    readonly property bool older: plan !== null && plan.older === true
    readonly property var back: hit ? Discover.canRollback(hit.id) : ({ available: false, version: "" })
    readonly property real listHeight: Math.max(96, Math.min(176, (parent ? parent.height : 640) - 440))
    readonly property var groups: plan ? [
        { key: "added", label: qsTr("Added"), count: plan.added.length },
        { key: "removed", label: qsTr("Removed"), count: plan.removed.length },
        { key: "updated", label: qsTr("Updated"), count: plan.updated.length },
        { key: "config", label: qsTr("Config"), count: plan.configChanged }
    ].filter(g => g.count >= 0 && plan.changesKnown !== false) : []
    readonly property var rows: {
        if (!plan)
            return []
        switch (group) {
        case "added": return plan.added.map(m => ({ title: m.title, change: m.version, tone: "add" }))
        case "removed": return plan.removed.map(m => ({ title: m.title, change: m.version, tone: "remove" }))
        case "updated": return plan.updated.map(m => ({ title: m.title, change: qsTr("%1 to %2").arg(m.from).arg(m.to), tone: "update" }))
        }
        const out = [{ title: qsTr("%Ln config files change", "", plan.configChanged), change: "", tone: "file" }]
        for (const f of plan.configKept)
            out.push({ title: f, change: qsTr("Yours is kept"), tone: "keep" })
        return out
    }

    function openFor(target, version, intent) {
        playAfter = ""
        playTarget = {}
        hit = target
        versionId = version
        askBack = intent === "rollback" && Discover.canRollback(target.id).available
        Discover.askPlansAgain()
        plan = Discover.updatePlan(target.id, version)
        const active = Discover.jobFor(target.id, plan ? plan.instanceId : "")
        job = active && (active.kind === "update" || active.kind === "rollback") && active.phase !== "done" ? active : null
        group = plan && plan.updated.length > 0 ? "updated" : plan && plan.added.length > 0 ? "added" : plan && plan.configChanged >= 0 ? "config" : "updated"
        open()
    }

    function start() {
        // The version that is shown, also when a newer list of them came in meanwhile.
        job = Discover.updatePack(hit.id, plan && plan.versionId ? plan.versionId : versionId)
    }

    function rollBack() {
        job = Discover.rollback(hit.id)
    }

    // The list of changes is fetched after the dialog opens; this picks it up when it lands.
    Connections {
        target: Discover
        enabled: dialog.visible && dialog.mode === "review"
        function onRevisionChanged() {
            if (!dialog.hit || !dialog.plan || !dialog.plan.loading)
                return
            dialog.plan = Discover.updatePlan(dialog.hit.id, dialog.versionId)
            if (dialog.plan && dialog.plan.updated.length === 0 && dialog.plan.added.length > 0)
                dialog.group = "added"
        }
    }

    width: Math.min(560, parent ? parent.width - 48 : 560)
    title: {
        const j = job
        switch (mode) {
        case "review": return older ? qsTr("Change to %1").arg(Util.versionLabel(plan.to)) : hit ? qsTr("Update %1").arg(hit.title) : ""
        case "confirmBack": return hit ? qsTr("Roll back %1").arg(hit.title) : ""
        case "working": return j && j.kind === "rollback" ? qsTr("Rolling back to %1").arg(j.versionNumber) : j ? (older ? qsTr("Change to %1") : qsTr("Updating to %1")).arg(j.versionNumber) : ""
        case "updated": return (older ? qsTr("Now on %1") : qsTr("Updated to %1")).arg(j.versionNumber)
        case "rolledBack": return qsTr("Back on %1").arg(j.versionNumber)
        case "failed": return j.kind === "rollback" ? qsTr("The roll back stopped") : qsTr("The update stopped")
        }
        return ""
    }
    subtitle: {
        const j = job
        switch (mode) {
        case "review": return plan ? qsTr("From %1 to %2, in the instance %3.").arg(plan.from).arg(plan.to).arg(plan.instanceName) : ""
        case "confirmBack": return qsTr("Go back to %1, the version before the last update.").arg(back.version)
        case "working": return hit ? hit.title : ""
        case "updated": return older ? qsTr("From %1 to %2, in the instance %3.").arg(plan.from).arg(plan.to).arg(plan.instanceName) : Discover.canRollBack ? qsTr("The instance is up to date. If something is wrong, you can go back to %1 on its page.").arg(j.fromVersion) : qsTr("The instance is up to date.")
        case "rolledBack": return qsTr("Your worlds and the mods you added yourself weren't changed.")
        case "failed": return j.error
        }
        return ""
    }

    // Review: the two versions, what changed, and what stays.
    Item {
        visible: dialog.mode === "review" && dialog.plan !== null
        width: parent.width
        height: 56

        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.line
        }
        Row {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Label {
                text: dialog.plan ? dialog.plan.from : ""
                role: "title"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                name: "arrow-right"
                size: 16
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: dialog.plan ? dialog.plan.to : ""
                role: "title"
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Column {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Label {
                anchors.right: parent.right
                text: dialog.plan ? qsTr("Up to %1 to download").arg(Util.fileSize(dialog.plan.size)) : ""
                role: "small"
                color: Theme.textMuted
            }
            Label {
                anchors.right: parent.right
                // How long it takes depends on the connection; nothing here knows.
                visible: false
                text: ""
                role: "caption"
                color: Theme.textDim
            }
        }
    }

    Tabs {
        objectName: "packUpdateTabs"
        visible: dialog.mode === "review" && dialog.plan !== null && dialog.groups.length > 0
        width: parent.width
        tabs: dialog.groups
        current: dialog.group
        onPicked: key => {
            dialog.group = key
            current = Qt.binding(() => dialog.group)
        }
    }

    ListView {
        id: list
        readonly property string notes: dialog.plan && dialog.plan.notes ? dialog.plan.notes : ""
        visible: dialog.mode === "review" && dialog.plan !== null
        width: parent.width
        height: dialog.listHeight
        clip: true
        model: dialog.rows
        boundsBehavior: Flickable.StopAtBounds
        // Plain rows: a tab stop of its own so the keyboard can read down them.
        activeFocusOnTab: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("What changes")

        Keys.onPressed: event => scroller.key(event)

        DiscoverFocusScroll {
            id: scroller
            view: list
            margin: 2
        }

        ScrollBar.vertical: ScrollBar {}

        FocusRing {
            parent: list
            anchors.margins: 2
            ringRadius: Theme.radius
            visible: list.activeFocus
        }

        Label {
            id: nothing
            readonly property bool failed: dialog.plan !== null && dialog.plan.changesFailed === true
            visible: list.count === 0 && list.notes === ""
            anchors.centerIn: parent
            anchors.verticalCenterOffset: failed ? -20 : 0
            text: failed ? qsTr("Modrinth did not answer, so what changes is not known")
                : dialog.plan && dialog.plan.loading ? qsTr("Comparing the two versions")
                : dialog.plan && dialog.plan.changesKnown === false ? qsTr("The pack does not list what changed between these versions")
                : qsTr("Nothing here")
            color: Theme.textDim
        }

        Button {
            objectName: "packUpdateAskAgain"
            visible: nothing.visible && nothing.failed
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: nothing.bottom
            anchors.topMargin: 10
            size: "sm"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: {
                Discover.askPlansAgain()
                dialog.plan = Discover.updatePlan(dialog.hit.id, dialog.versionId)
            }
        }

        // A pack that doesn't list its mods can still come with words about them.
        header: Column {
            width: list.width - 14
            spacing: 6
            visible: list.notes !== ""
            height: visible ? implicitHeight : 0

            Label {
                text: dialog.plan ? qsTr("What %1 changes").arg(Util.versionLabel(dialog.plan.to)) : ""
                role: "strong"
            }
            Text {
                width: parent.width
                text: list.notes
                textFormat: Text.RichText
                wrapMode: Text.WordWrap
                color: Theme.textMuted
                font.family: Theme.fontUi
                font.pixelSize: 13
                linkColor: Theme.accentText
                onLinkActivated: url => App.openExternal(url)
            }
        }

        delegate: Item {
            id: change

            required property var modelData

            width: list.width
            height: 36

            Loader {
                x: 4
                anchors.verticalCenter: parent.verticalCenter
                width: 22
                height: 22
                sourceComponent: change.modelData.tone === "file" || change.modelData.tone === "keep" ? fileMark : glyphMark
            }
            Component {
                id: glyphMark
                PixelGlyph {
                    name: change.modelData.title
                    cornerRadius: 5
                }
            }
            Component {
                id: fileMark
                Icon {
                    name: change.modelData.tone === "keep" ? "shield-check" : "file-cog"
                    size: 18
                    color: change.modelData.tone === "keep" ? Theme.positive : Theme.textMuted
                }
            }

            Label {
                x: 38
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - changeText.width - 22
                text: change.modelData.title
                role: "strong"
            }
            Label {
                id: changeText
                anchors.right: parent.right
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width * 0.5)
                horizontalAlignment: Text.AlignRight
                text: change.modelData.change
                role: "small"
                tabular: true
                color: change.modelData.tone === "add" ? Theme.positive : change.modelData.tone === "remove" ? Theme.danger : change.modelData.tone === "update" ? Theme.info : Theme.textMuted
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.line
                opacity: 0.6
            }
        }
    }

    Column {
        visible: (dialog.mode === "review" || dialog.mode === "confirmBack") && dialog.plan !== null
        width: parent.width
        spacing: 6

        Label {
            text: qsTr("What stays")
            role: "group"
            color: Theme.textMuted
        }
        Repeater {
            model: dialog.plan ? dialog.plan.keeps : []

            Item {
                id: kept

                required property var modelData

                width: parent.width
                height: 22

                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "circle-check"
                    size: 15
                    color: Theme.positive
                }
                Label {
                    id: keptLabel
                    x: 24
                    anchors.verticalCenter: parent.verticalCenter
                    text: kept.modelData.label
                    role: "strong"
                }
                Label {
                    anchors.left: keptLabel.right
                    anchors.leftMargin: 10
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: kept.modelData.detail
                    role: "small"
                    color: Theme.textDim
                }
            }
        }
    }

    // Working: progress through the stages.
    Column {
        visible: dialog.mode === "working"
        width: parent.width
        spacing: 10

        Item {
            width: parent.width
            height: 20

            Label {
                width: parent.width - pct.width - 10
                text: dialog.job ? Util.stageTitle(dialog.job.stage) : ""
                role: "strong"
            }
            Label {
                id: pct
                anchors.right: parent.right
                text: dialog.job ? qsTr("%1%").arg(Math.round(dialog.job.progress * 100)) : ""
                role: "small"
                tabular: true
                color: Theme.textMuted
            }
        }
        ProgressBar {
            objectName: "packUpdateProgress"
            width: parent.width
            value: dialog.job ? dialog.job.progress : 0
        }
        Label {
            width: parent.width
            text: dialog.job && dialog.job.kind === "rollback" ? qsTr("Your worlds are not touched. You can close this window; it continues in the queue.") : qsTr("Your worlds and your own mods are not touched. You can close this window; it continues in the queue.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }

    // Updated or rolled back: what happened, and the way back.
    Column {
        visible: dialog.mode === "updated" || dialog.mode === "rolledBack"
        width: parent.width
        spacing: 10

        Rectangle {
            width: parent.width
            height: doneRow.height + 24
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.line

            Row {
                id: doneRow
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28
                spacing: 10

                Icon {
                    name: "circle-check"
                    size: 20
                    color: Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width - 30
                    anchors.verticalCenter: parent.verticalCenter
                    text: said + (dialog.job && dialog.job.note !== "" ? "\n" + dialog.job.note + "." : "")
                    readonly property string said: {
                        if (dialog.mode === "rolledBack")
                            return qsTr("The instance is back on %1. You can update again at any time.").arg(dialog.job ? dialog.job.versionNumber : "")
                        const p = dialog.plan
                        if (!p)
                            return ""
                        if (p.changesKnown === false)
                            return qsTr("%1 is now on %2.").arg(p.instanceName).arg(p.to)
                        return p.configChanged >= 0 ? qsTr("%1 added, %2 removed, %3 updated.").arg(p.added.length).arg(p.removed.length).arg(p.updated.length) + " " + qsTr("%Ln config files changed, yours kept.", "", p.configChanged)
                            : qsTr("%1 added, %2 removed, %3 updated.").arg(p.added.length).arg(p.removed.length).arg(p.updated.length)
                    }
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
            }
        }
        Label {
            visible: dialog.mode === "updated" && dialog.back.available
            width: parent.width
            text: qsTr("If something is wrong, you can roll back to %1. Your worlds and your own mods stay as they are.").arg(dialog.back.version)
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.25
        }
    }

    // Failed: nothing was changed.
    Rectangle {
        visible: dialog.mode === "failed"
        width: parent.width
        height: failRow.height + 24
        radius: Theme.radius
        color: Theme.alpha(Theme.danger, 0.08)
        border.width: 1
        border.color: Theme.alpha(Theme.danger, 0.3)

        Row {
            id: failRow
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 28
            spacing: 10

            Icon {
                name: "circle-alert"
                size: 20
                color: Theme.danger
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - 30
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Nothing was changed. The instance still runs %1.").arg(dialog.job ? dialog.job.fromVersion : "")
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
    }

    actions: [
        Button {
            objectName: "packUpdateCancel"
            visible: dialog.mode === "review" || dialog.mode === "failed" || dialog.mode === "confirmBack"
            text: dialog.mode === "failed" ? qsTr("Close") : qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "packUpdateConfirm"
            visible: dialog.mode === "review" && dialog.plan !== null && dialog.plan.versionId !== ""
            variant: "primary"
            iconName: dialog.older ? "arrow-right" : "arrow-up"
            text: dialog.plan ? (dialog.older ? qsTr("Change to %1") : qsTr("Update to %1")).arg(Util.versionLabel(dialog.plan.to)) : ""
            onClicked: dialog.start()
        },
        Button {
            objectName: "packRollbackConfirm"
            visible: dialog.mode === "confirmBack"
            variant: "primary"
            iconName: "undo-2"
            text: qsTr("Roll back to %1").arg(Util.versionLabel(dialog.back.version))
            onClicked: dialog.rollBack()
        },
        Button {
            objectName: "packUpdateRetry"
            visible: dialog.mode === "failed"
            variant: "primary"
            iconName: "rotate-ccw"
            text: qsTr("Try again")
            onClicked: dialog.job.kind === "rollback" ? dialog.rollBack() : dialog.start()
        },
        Button {
            visible: dialog.mode === "working"
            text: qsTr("Hide")
            onClicked: dialog.close()
        },
        Button {
            objectName: "packRollback"
            visible: dialog.mode === "updated" && dialog.back.available
            iconName: "undo-2"
            text: qsTr("Roll back to %1").arg(Util.versionLabel(dialog.back.version))
            onClicked: dialog.rollBack()
        },
        Button {
            visible: dialog.mode === "updated"
            text: qsTr("Open instance")
            onClicked: {
                dialog.close()
                dialog.openInstanceRequested(dialog.plan.instanceId)
            }
        },
        Button {
            objectName: "packUpdateAgain"
            visible: dialog.mode === "rolledBack"
            text: qsTr("Update again")
            onClicked: {
                dialog.job = null
                dialog.askBack = false
                dialog.plan = Discover.updatePlan(dialog.hit.id, dialog.versionId)
            }
        },
        Button {
            objectName: "packUpdateDone"
            visible: dialog.mode === "updated" || dialog.mode === "rolledBack"
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
