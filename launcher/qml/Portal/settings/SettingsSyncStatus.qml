import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "SettingsText.js" as SettingsText

// Where sync stands: whether anything differs, what the next sync would copy
// and from where, and what the last one did.
Panel {
    id: block

    signal reviewRequested()

    readonly property bool syncing: SettingsSync.state === "syncing"
    readonly property bool checking: SettingsSync.state === "checking"
    readonly property bool first: SettingsSync.firstSource.length > 0
    // Everything that differs, and the part of it the next sync would copy. The rest was
    // unticked in the review or undone, and stays as it is until it is ticked again.
    readonly property int differing: SettingsSync.pendingCount
    readonly property int waiting: first ? differing : SettingsSync.selectedCount
    readonly property int held: differing - waiting
    readonly property int waitingInstances: first ? SettingsSync.pending.length
        : SettingsSync.pending.filter(group => group.changes.some(change => SettingsSync.skipped[change.changeId] !== true)).length
    readonly property var source: SettingsSync.source
    // The first copy comes from another PC, or there is an instance to copy from.
    readonly property bool hasSource: source !== null || SettingsSync.fromOtherPc
    readonly property string sourceName: SettingsSync.fromOtherPc ? qsTr("your other PC") : source ? source.name : ""
    readonly property bool sourceGone: !source && !first && SettingsSync.rule === "fixed" && SettingsSync.fixedSource.length > 0
    readonly property var last: SettingsSync.history.length > 0 ? SettingsSync.history[0] : null
    readonly property bool stackedActions: width < 560

    width: parent ? parent.width : 0
    height: content.height + 36

    Column {
        id: content
        x: 18
        y: 18
        width: parent.width - 36
        spacing: 16

        Item {
            width: parent.width
            height: block.stackedActions ? Math.max(40, texts.height) + 12 + actions.height : Math.max(40, texts.height, actions.height)

            Rectangle {
                id: badge
                width: 40
                height: 40
                radius: 10
                color: block.waiting === 0 && !block.syncing && !block.checking && block.hasSource ? Theme.alpha(Theme.positive, Theme.dark ? 0.14 : 0.12) : Theme.accentWash

                Spinner {
                    anchors.centerIn: parent
                    visible: block.syncing || block.checking
                    running: visible
                    size: 18
                    color: Theme.accentText
                }
                Icon {
                    anchors.centerIn: parent
                    visible: !block.syncing && !block.checking
                    name: !block.hasSource ? "circle-dashed" : block.waiting > 0 ? "refresh-cw" : "check"
                    size: 19
                    color: block.waiting === 0 && block.hasSource ? Theme.positive : Theme.accentText
                }
            }

            Column {
                id: texts
                x: 54
                width: (block.stackedActions ? parent.width : parent.width - actions.width - 16) - x
                anchors.verticalCenter: block.stackedActions ? undefined : parent.verticalCenter
                spacing: 3

                Label {
                    objectName: "syncHeadline"
                    width: parent.width
                    text: block.syncing ? qsTr("Copying settings")
                        : block.checking ? qsTr("Looking for differences")
                        : block.sourceGone ? qsTr("The instance to copy from is gone")
                        : !block.hasSource ? qsTr("Nothing to copy from yet")
                        : block.waiting > 0 ? qsTr("%1 in %2").arg(qsTr("%Ln settings differ", "", block.waiting)).arg(qsTr("%Ln instances", "", block.waitingInstances))
                        : block.held > 0 ? qsTr("Everything else is in sync")
                        : qsTr("Everything is in sync")
                    role: "title"
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Label {
                    width: parent.width
                    text: block.syncing ? qsTr("Backing up the old files, then writing the new ones.")
                        : block.checking ? qsTr("Reading the settings of every instance that takes part.")
                        : block.sourceGone ? qsTr("Nothing is copied until you choose another one below.")
                        : !block.hasSource ? qsTr("Play an instance once and Portal has settings to copy to the others.")
                        : block.waiting === 0 && block.held > 0 ? qsTr("%1 not changed, because you skipped or undid them. Choose Review changes to select them again.").arg(qsTr("%Ln settings are", "", block.held))
                        : block.waiting === 0 ? qsTr("Every instance that takes part has the same settings in the categories below.")
                        : block.first ? qsTr("A first sync copies them from %1. Nothing is copied until you have looked through the list.").arg(block.sourceName)
                        : SettingsSync.rule === "fixed" ? qsTr("The next sync copies them from %1, the instance you chose.").arg(block.sourceName)
                        : qsTr("The next sync copies them from %1, the instance you played last.").arg(block.sourceName)
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
                // Kinds switched on lately: a launch leaves them alone until the first look is over.
                Label {
                    objectName: "syncUnseen"
                    visible: SettingsSync.unseen.length > 0 && SettingsSync.automatic && !block.first && !block.syncing && !block.sourceGone && !!block.source
                    width: parent.width
                    text: block.differing > 0 ? qsTr("Not copied by itself yet: %1. Sync once here first.").arg(SettingsSync.unseen.join(", "))
                        : qsTr("Not copied by itself yet: %1. That starts when no game is running and Portal can read every instance.").arg(SettingsSync.unseen.join(", "))
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }

            Row {
                id: actions
                x: block.stackedActions ? 54 : parent.width - width
                y: block.stackedActions ? Math.max(40, texts.height) + 12 : Math.round((parent.height - height) / 2)
                spacing: 8

                Button {
                    objectName: "syncReviewButton"
                    visible: block.differing > 0 && !block.syncing
                    variant: block.first ? "primary" : "secondary"
                    iconName: "list-checks"
                    text: qsTr("Review changes")
                    onClicked: block.reviewRequested()
                }
                Button {
                    objectName: "syncNowButton"
                    visible: block.waiting > 0 && !block.first && !block.syncing
                    variant: "primary"
                    iconName: "refresh-cw"
                    text: qsTr("Sync now")
                    tip: qsTr("Copies every selected change in the list. You can undo it afterwards.")
                    onClicked: SettingsSync.syncNow()
                }
                Button {
                    objectName: "syncCheckButton"
                    visible: block.waiting === 0 && !block.syncing
                    busy: block.checking
                    iconName: "rotate-cw"
                    text: qsTr("Check again")
                    onClicked: SettingsSync.check()
                }
            }
        }

        ProgressBar {
            visible: block.syncing
            width: parent.width
            value: SettingsSync.progress
        }

        Rectangle {
            visible: block.last !== null
            width: parent.width
            height: 1
            color: Theme.line
        }

        // The last sync: when, from where, how much.
        Item {
            id: facts
            visible: block.last !== null
            width: parent.width
            height: 38

            readonly property real cell: Math.floor((width - undoLast.width - 12) / 3)

            component Fact: Column {
                property string caption
                property string value

                spacing: 3

                Label {
                    width: parent.width
                    text: parent.caption
                    role: "small"
                    color: Theme.textDim
                }
                Label {
                    width: parent.width - 12
                    text: parent.value
                    role: "strong"
                }
            }

            Fact {
                width: facts.cell
                caption: qsTr("Last synced")
                value: block.last ? SettingsText.when(block.last.at) : ""
            }
            Fact {
                x: facts.cell
                width: facts.cell
                caption: qsTr("Copied from")
                value: block.last ? block.last.source : ""
            }
            Fact {
                x: facts.cell * 2
                width: facts.cell
                caption: qsTr("Changed")
                value: block.last ? qsTr("%1 in %2").arg(qsTr("%Ln settings", "", block.last.changes)).arg(qsTr("%Ln instances", "", block.last.instances)) : ""
            }

            Item {
                id: undoLast
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(undoButton.visible ? undoButton.width : 0, undoneTag.visible ? undoneTag.width : 0)
                height: Theme.controlHeightSm

                Button {
                    id: undoButton
                    objectName: "syncUndoLast"
                    visible: block.last !== null && block.last.canUndo && !block.last.undone
                    size: "sm"
                    iconName: "undo-2"
                    text: qsTr("Undo")
                    tip: qsTr("Put back the settings from before this sync")
                    onClicked: SettingsSync.undo(block.last.syncId)
                }
                SettingsTag {
                    id: undoneTag
                    visible: block.last !== null && block.last.undone
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Undone")
                }
            }
        }
    }
}
