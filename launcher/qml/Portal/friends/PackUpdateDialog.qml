import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// A pack you joined, from the member's side. When the owner pushed an update
// it shows their note and exactly what changes before anything is applied,
// lets you choose the optional mods, and asks separately about files that
// do not come from Modrinth.
Dialog {
    id: dialog

    property var pack: null
    // review, confirm, working, done, leave
    property string view: "review"

    readonly property var update: pack ? pack.update : null
    readonly property var crew: pack && Crew.revision >= 0 ? Crew.of(pack.packId) : ({})
    // The member list does not always say who the owner is.
    readonly property string ownerName: pack && pack.ownerName.length > 0 ? pack.ownerName : qsTr("The owner")
    // Friends the owner lets change the pack, whose changes are in this update.
    readonly property string changers: update && update.liveBy ? update.liveBy.slice(0, 3).join(", ") : ""
    readonly property bool onlyLive: update !== null && update.onlyLive === true
    readonly property bool firstInstall: update !== null && update.firstInstall === true
    readonly property var files: update ? update.externalFiles : []
    readonly property var instance: Library.revision >= 0 && pack ? Library.byId(pack.instanceId) : null
    readonly property int changeCount: update ? update.added.length + update.updated.length + update.removed.length : 0
    readonly property real room: parent ? parent.height - 48 - 140 : 480
    // Below the scrolling part: the crash switch and the buttons, with their gaps.
    readonly property real chrome: 12 + (crashShare.visible ? crashShare.height + 14 : 0) + Theme.controlHeight
    // As tall as the content, or as tall as whole rows fit: the review never
    // rests with a change or an optional mod cut in half.
    readonly property real reviewViewport: guard.fit(room - chrome)
    readonly property real wanted: view === "review" ? reviewViewport + chrome : view === "confirm" ? 300 : view === "leave" ? 170 : view === "done" ? 210 + (doneList.visible ? doneList.height + 14 : 0) : 210
    readonly property real bodyHeight: Math.max(170, Math.min(wanted, room))
    // What must not be cut at the top or bottom of the scrolling part, in its own coordinates.
    readonly property var snapRows: {
        const out = noteCard.visible ? [[noteCard.y, noteCard.y + noteCard.height]] : []
        if (update) {
            out.push([changesRow.y, changesRow.y + changesRow.height])
            for (let i = 0; i < changeCount; i++)
                out.push([diffFrame.y + 4 + i * 34, diffFrame.y + 38 + i * 34])
        }
        if (optionalBlock.visible) {
            out.push([optionalBlock.y + optionalHead.y, optionalBlock.y + optionalHead.y + optionalHead.height])
            for (let i = 0; i < pack.optionalMods.length; i++)
                out.push([optionalBlock.y + optionalRows.y + i * 44, optionalBlock.y + optionalRows.y + 44 + i * 44])
        }
        out.push([peopleRow.y, peopleRow.y + peopleRow.height])
        return out
    }

    // The owner may push another one while this is open. What was read and agreed to was the one before.
    readonly property string updateVersion: update ? update.version + (update.live || "") : ""
    onUpdateVersionChanged: {
        if (view === "confirm")
            view = "review"
    }

    signal navigate(string page, var args)

    // Puts the keyboard on the list of changes, for scripted runs.
    function focusList() {
        scroll.forceActiveFocus(Qt.TabFocusReason)
    }

    function show(target) {
        pack = target
        view = "review"
        Crew.look(target.packId)
        if (!opened)
            open()
    }

    function apply() {
        view = "working"
        Sharing.update(pack)
        // Refused, the game running for one; the reason is in a message.
        if (pack && pack.busy === "")
            view = pack.updateAvailable ? "review" : "done"
    }

    width: Math.min(640, roomWide - 48)
    title: !pack ? "" : view === "confirm" ? (files.length === 1 ? qsTr("Add 1 file that is not from Modrinth?") : qsTr("Add %1 files that are not from Modrinth?").arg(files.length))
         : view === "done" ? qsTr("%1 is up to date").arg(Social.clip(pack.name, 36))
         : view === "leave" ? qsTr("Leave %1?").arg(Social.clip(pack.name, 40))
         : firstInstall ? qsTr("Finish installing %1").arg(Social.clip(pack.name, 32)) : update || view === "working" ? qsTr("Update for %1").arg(Social.clip(pack.name, 38))
         : Social.clip(pack.name, 48)
    subtitle: !pack ? "" : view === "confirm" ? qsTr("These did not come from Modrinth. %1 uploaded them, and nobody else has checked them. Only add them if you trust whoever shares this pack.").arg(dialog.ownerName)
                                                         + (update && update.settings ? " " + qsTr("Their settings files come along, and nobody has checked those either.") : "")
            : view === "done" && changers.length > 0 ? qsTr("You have everything %1 changed.").arg(changers)
            : view === "done" ? qsTr("You are on version %1, the newest one.").arg(pack.version)
            : view === "leave" ? qsTr("You keep the instance and your worlds. It stops updating and becomes an ordinary instance.")
            : view === "working" ? qsTr("Your worlds and your own mods stay. Nothing changes until everything is here.")
            : firstInstall ? qsTr("The pack is in your library, but its files did not finish downloading. Version %1 is the newest.").arg(update.version)
            : pack.declined && onlyLive ? qsTr("You said no to these changes, so Play leaves the pack alone. You can still bring them in here.")
            : onlyLive ? qsTr("%1 changed the pack, and %2 lets them. It comes in the next time you play, or update now and look it over first.").arg(changers.length > 0 ? changers : qsTr("A friend")).arg(dialog.ownerName)
            : pack.declined ? qsTr("You said no to version %1, so Play leaves it alone. You can still bring it in here.").arg(update.version)
            // Starting the pack pulls the owner's version in before the game opens, so this is
            // where to look at it first, not the only way it can arrive.
            : update && update.pushedAt > 0 ? qsTr("%1 pushed version %2 %3. It comes in the next time you play, or update now and look it over first.").arg(dialog.ownerName).arg(update.version).arg(Social.ago(update.pushedAt)) + (changers.length > 0 ? " " + qsTr("%1 changed something since, which is in it too.").arg(changers) : "")
            : update ? qsTr("%1 pushed version %2. It comes in the next time you play, or update now and look it over first.").arg(dialog.ownerName).arg(update.version)
            : pack.ended ? qsTr("This pack is not shared with you any more, or its owner took it down. It gets no more updates. You keep the instance and your worlds.")
            : pack.unchecked ? qsTr("You are on version %1. Whether there is a newer one could not be found out just now.").arg(pack.version)
            : pack.ownerUploading ? qsTr("You are on version %1. A newer one is still being uploaded.").arg(pack.version)
            : pack.ownerName.length > 0 ? qsTr("Shared by %1. You are on version %2.").arg(pack.ownerName).arg(pack.version)
            : qsTr("You are on version %1.").arg(pack.version)

    onViewChanged: swap.restart()
    onClosed: pack = null

    Connections {
        target: dialog.pack
        ignoreUnknownSignals: true
        function onBusyChanged() {
            if (dialog.pack.busy === "" && dialog.view === "working")
                // Still waiting means it did not go through; the reason is in a message.
                dialog.view = dialog.pack.updateAvailable ? "review" : "done"
        }
    }

    Item {
        id: box
        width: parent.width
        height: dialog.bodyHeight

        Keys.onPressed: event => {
            if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter)
                return
            const item = box.Window.activeFocusItem
            if (item && typeof item.click === "function" && item.enabled) {
                item.click()
                event.accepted = true
            }
        }

        NumberAnimation {
            id: swap
            target: stage
            property: "opacity"
            from: 0
            to: 1
            duration: Theme.normal
        }

        Item {
            id: stage
            anchors.fill: parent

            // Review: the note, the changes, your optional mods.
            Item {
                anchors.fill: parent
                visible: dialog.view === "review"

                Flickable {
                    id: scroll
                    objectName: "updateScroll"
                    anchors.top: parent.top
                    anchors.bottom: crashShare.top
                    anchors.bottomMargin: 12
                    // The scroll bar has its place in the dialog's padding, so the rows end where the buttons do.
                    width: parent.width + 12
                    clip: true
                    contentHeight: reviewColumn.height
                    boundsBehavior: Flickable.StopAtBounds
                    // The changes are plain rows, so the area is a tab stop of its own.
                    activeFocusOnTab: true

                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("What changes")

                    // Only while the area itself has the keyboard: a switch inside it moves on to the next one.
                    Keys.onPressed: event => {
                        if (scroll.Window.activeFocusItem === scroll)
                            guard.key(event)
                    }

                    // Just outside the area, in the dialog's own padding, so it covers no row.
                    FocusRing {
                        parent: scroll.parent
                        anchors.fill: undefined
                        x: scroll.x - 4
                        y: scroll.y - 4
                        width: scroll.width + 8
                        height: scroll.height + 8
                        ringRadius: Theme.radiusLg
                        visible: scroll.activeFocus
                    }

                    SmoothWheel {
                        id: wheel
                        flickable: scroll
                    }

                    ScrollGuard {
                        id: guard
                        flickable: scroll
                        rows: dialog.snapRows
                        wheel: wheel
                    }

                    ScrollBar.vertical: ScrollBar {
                        persistent: true
                    }

                    Column {
                        id: reviewColumn
                        width: parent.width - 12
                        spacing: 0

                        // The owner's note
                        Rectangle {
                            id: noteCard
                            readonly property string record: dialog.update === null && dialog.pack ? dialog.pack.lastChangelog : ""
                            visible: record.length > 0
                            width: parent.width
                            height: visible ? noteColumn.height + 28 : 0
                            radius: Theme.radiusLg
                            color: Theme.raised
                            border.width: 1
                            border.color: Theme.line

                            Column {
                                id: noteColumn
                                x: 14
                                y: 14
                                width: parent.width - 28
                                spacing: 8

                                Row {
                                    spacing: 8

                                    Label {
                                        text: qsTr("What the last update changed on this PC")
                                        role: "strong"
                                        font.weight: Font.DemiBold
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                }
                                Label {
                                    readonly property string note: noteCard.record
                                    width: parent.width
                                    text: note.length > 0 ? note : qsTr("No note with this version.")
                                    color: note.length > 0 ? Theme.text : Theme.textDim
                                    wrapMode: Text.WordWrap
                                    elide: Text.ElideNone
                                    lineHeight: 1.4
                                }
                            }
                        }

                        Item { width: 1; height: 18; visible: dialog.update !== null && noteCard.visible }

                        Row {
                            id: changesRow
                            visible: dialog.update !== null
                            spacing: 8

                            Label {
                                text: qsTr("What changes")
                                role: "title"
                            }
                            Label {
                                text: dialog.changeCount
                                role: "small"
                                tabular: true
                                color: Theme.textDim
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                        Item { width: 1; height: 8; visible: dialog.update !== null }
                        Rectangle {
                            id: diffFrame
                            visible: dialog.update !== null
                            width: parent.width
                            height: diff.height + 8
                            radius: Theme.radiusLg
                            color: Theme.window
                            border.width: 1
                            border.color: Theme.line

                            ShareDiffList {
                                id: diff
                                y: 4
                                width: parent.width
                                memberSide: true
                                changes: dialog.update
                            }
                        }

                        Item { width: 1; height: 18; visible: optionalBlock.visible }

                        Column {
                            id: optionalBlock
                            visible: dialog.pack !== null && dialog.pack.optionalMods.length > 0
                            width: parent.width
                            spacing: 0

                            Column {
                                id: optionalHead
                                width: parent.width

                                Label {
                                    text: qsTr("Optional mods")
                                    role: "title"
                                }
                                Item { width: 1; height: 3 }
                                Label {
                                    width: parent.width
                                    text: qsTr("%1 left these up to you. You can change your mind later.").arg(dialog.ownerName)
                                    role: "small"
                                    color: Theme.textDim
                                }
                            }
                            Item { width: 1; height: 8 }

                            Column {
                                id: optionalRows
                                width: parent.width

                                Repeater {
                                    model: dialog.pack ? dialog.pack.optionalMods : []

                                    Item {
                                        id: choice

                                        required property var modelData

                                        width: optionalBlock.width
                                        height: 44

                                        PixelGlyph {
                                            y: 8
                                            width: 28
                                            height: 28
                                            cornerRadius: 7
                                            name: choice.modelData.name
                                        }
                                        Label {
                                            id: choiceName
                                            x: 40
                                            y: 5
                                            width: Math.min(implicitWidth, parent.width - 40 - 120)
                                            text: choice.modelData.name
                                            role: "strong"
                                        }
                                        Rectangle {
                                            visible: choice.modelData.fresh
                                            anchors.left: choiceName.right
                                            anchors.leftMargin: 8
                                            anchors.verticalCenter: choiceName.verticalCenter
                                            width: freshLabel.implicitWidth + 10
                                            height: 16
                                            radius: 4
                                            color: Theme.accentWash

                                            Label {
                                                id: freshLabel
                                                anchors.centerIn: parent
                                                text: qsTr("New choice")
                                                role: "meta"
                                                color: Theme.accentText
                                            }
                                        }
                                        Label {
                                            x: 40
                                            y: 24
                                            width: parent.width - 40 - 70
                                            text: choice.modelData.detail
                                            role: "small"
                                            color: Theme.textDim
                                        }
                                        Switch {
                                            objectName: "optional-" + choice.modelData.modId
                                            quiet: true
                                            anchors.right: parent.right
                                            anchors.rightMargin: 4
                                            anchors.verticalCenter: parent.verticalCenter
                                            checked: choice.modelData.enabled
                                            onToggled: Sharing.setOptional(dialog.pack, choice.modelData.modId, checked)
                                            Accessible.name: qsTr("Use %1").arg(choice.modelData.name)
                                        }
                                    }
                                }
                            }
                        }

                        Item { width: 1; height: 18 }

                        Row {
                            id: peopleRow
                            spacing: 10

                            FriendAvatarStack {
                                people: dialog.pack ? dialog.pack.members : []
                                limit: 6
                                size: 22
                                ringColor: Theme.surface
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                text: dialog.pack ? Format.count(dialog.pack.members.length, qsTr("1 person in this pack"), qsTr("%1 people in this pack")) : ""
                                role: "small"
                                color: Theme.textMuted
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                        Item { width: 1; height: 4 }
                    }
                }

                // What the owner can see if the pack crashes on this PC. Off until you turn it on.
                Rectangle {
                    id: crashShare
                    // Nothing collects crash summaries, so there is nothing to offer here.
                    visible: Sharing.capabilities.crashReports
                    anchors.bottom: reviewFooter.top
                    anchors.bottomMargin: visible ? 14 : 0
                    width: parent.width
                    height: visible ? 56 : 0
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Icon {
                        x: 16
                        anchors.verticalCenter: parent.verticalCenter
                        name: "shield-check"
                        size: 16
                        color: crashSwitch.checked ? Theme.positive : Theme.textDim
                    }
                    Label {
                        x: 46
                        y: 10
                        width: parent.width - 46 - 76
                        text: dialog.pack ? qsTr("Share crash summaries with %1").arg(dialog.pack.ownerName) : ""
                        role: "strong"
                    }
                    Label {
                        x: 46
                        y: 30
                        width: parent.width - 46 - 76
                        text: dialog.pack ? qsTr("%1 sees which mod likely crashed the game. Never logs or files.").arg(dialog.pack.ownerName) : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                    Switch {
                        id: crashSwitch
                        objectName: "shareCrashes"
                        quiet: true
                        anchors.right: parent.right
                        anchors.rightMargin: 16
                        anchors.verticalCenter: parent.verticalCenter
                        onToggled: if (dialog.pack) Sharing.setShareCrashes(dialog.pack, checked)
                        Accessible.name: dialog.pack ? qsTr("Share crash summaries with %1").arg(dialog.pack.ownerName) : ""
                    }
                    Binding {
                        target: crashSwitch
                        property: "checked"
                        value: dialog.pack ? dialog.pack.shareCrashes : false
                    }
                }

                Item {
                    id: reviewFooter
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: Theme.controlHeight

                    Button {
                        visible: dialog.update === null
                        objectName: "packLeave"
                        variant: "ghost"
                        iconName: "log-out"
                        text: qsTr("Leave pack")
                        onClicked: dialog.view = "leave"
                    }
                    Row {
                        visible: dialog.update !== null && dialog.files.length > 0
                        anchors.left: parent.left
                        anchors.right: reviewButtons.left
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8

                        Icon {
                            name: "triangle-alert"
                            size: 15
                            color: Theme.warning
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Label {
                            width: parent.width - 23
                            text: Format.count(dialog.files.length, qsTr("1 file is not from Modrinth. You are asked about it next."), qsTr("%1 files are not from Modrinth. You are asked about them next."))
                            role: "small"
                            color: Theme.textMuted
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                    Row {
                        id: reviewButtons
                        anchors.right: parent.right
                        spacing: 8

                        // What friends changed in it and the tests of it, once its owner looks after it with others.
                        Button {
                            objectName: "packCrew"
                            visible: dialog.crew.known === true
                            iconName: "history"
                            text: dialog.crew.inside ? qsTr("Look after it together") : qsTr("Changes and tests")
                            onClicked: {
                                const id = dialog.pack.packId
                                dialog.close()
                                ShareFlow.showCrew(id, "changes")
                            }
                        }
                        Button {
                            text: dialog.update ? qsTr("Not now") : qsTr("Close")
                            onClicked: dialog.close()
                        }
                        Button {
                            visible: dialog.update === null && dialog.instance !== null
                            text: qsTr("Open instance")
                            onClicked: {
                                dialog.close()
                                dialog.navigate("instance", { id: dialog.pack.instanceId })
                            }
                        }
                        Button {
                            objectName: "packUpdateNow"
                            visible: dialog.update !== null
                            variant: "primary"
                            iconName: dialog.files.length > 0 ? "" : "download"
                            trailingIconName: dialog.files.length > 0 ? "arrow-right" : ""
                            text: dialog.files.length > 0 ? qsTr("Continue") : qsTr("Update now")
                            onClicked: dialog.files.length > 0 ? dialog.view = "confirm" : dialog.apply()
                        }
                    }
                }
            }

            // Confirm: files that are not from Modrinth.
            Item {
                anchors.fill: parent
                visible: dialog.view === "confirm"

                Rectangle {
                    anchors.top: parent.top
                    anchors.bottom: confirmFooter.top
                    anchors.bottomMargin: 16
                    width: parent.width
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.alpha(Theme.warning, 0.4)

                    ListView {
                        id: extraList
                        objectName: "packConfirmFiles"
                        anchors.fill: parent
                        anchors.topMargin: 4
                        anchors.bottomMargin: 4
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentHeight > height
                        activeFocusOnTab: interactive
                        keyNavigationEnabled: true
                        model: dialog.files
                        Accessible.role: Accessible.List
                        Accessible.name: qsTr("Files that are not from Modrinth")

                        SmoothWheel {
                            flickable: extraList
                        }
                        ScrollBar.vertical: ScrollBar {}

                        delegate: Item {
                                id: extra

                                required property var modelData
                                required property int index

                                width: ListView.view.width
                                height: 48
                                Accessible.role: Accessible.ListItem
                                Accessible.name: modelData.name + ", " + modelData.kind + ", " + Social.bytes(modelData.size)

                                Rectangle {
                                    visible: extra.index > 0
                                    x: 14
                                    width: parent.width - 28
                                    height: 1
                                    color: Theme.line
                                }
                                Rectangle {
                                    x: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 28
                                    height: 28
                                    radius: 7
                                    color: Theme.alpha(Theme.warning, 0.13)

                                    Icon {
                                        anchors.centerIn: parent
                                        name: "file-warning"
                                        size: 15
                                        color: Theme.warning
                                    }
                                }
                                Label {
                                    x: 54
                                    y: 8
                                    width: parent.width - 54 - 90
                                    text: extra.modelData.name
                                    font.family: Theme.fontMono
                                    font.pixelSize: 12
                                }
                                Label {
                                    x: 54
                                    y: 27
                                    text: extra.modelData.kind
                                    role: "small"
                                    color: Theme.textDim
                                }
                                Label {
                                    anchors.right: parent.right
                                    anchors.rightMargin: 16
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Social.bytes(extra.modelData.size)
                                    role: "small"
                                    tabular: true
                                    color: Theme.textMuted
                                }
                        }
                    }
                }

                Item {
                    id: confirmFooter
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: Theme.controlHeight

                    Button {
                        objectName: "packConfirmBack"
                        iconName: "arrow-left"
                        variant: "ghost"
                        text: qsTr("Back")
                        onClicked: dialog.view = "review"
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8

                        Button {
                            text: qsTr("Do not update")
                            onClicked: {
                                Sharing.declineUpdate(dialog.pack)
                                dialog.close()
                            }
                        }
                        Button {
                            objectName: "packConfirmAdd"
                            variant: "primary"
                            iconName: "shield-check"
                            text: dialog.files.length === 1 ? qsTr("Add the file and update") : qsTr("Add the files and update")
                            onClicked: dialog.apply()
                        }
                    }
                }
            }

            // Working
            Column {
                visible: dialog.view === "working"
                anchors.centerIn: parent
                width: Math.min(parent.width, 420)
                spacing: 12

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: dialog.pack ? dialog.pack.stage : ""
                    role: "title"
                }
                ProgressBar {
                    objectName: "packUpdateBar"
                    width: parent.width
                    height: 6
                    value: dialog.pack ? dialog.pack.progress : 0
                    indeterminate: dialog.view === "working" && value <= 0
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: dialog.pack && dialog.pack.progress > 0 ? Math.round(dialog.pack.progress * 100) + "%" : ""
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
            }
            Button {
                objectName: "packUpdateCancel"
                visible: dialog.view === "working"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                text: qsTr("Cancel")
                onClicked: Sharing.cancelUpdate(dialog.pack)
            }

            // Done
            Item {
                anchors.fill: parent
                visible: dialog.view === "done"

                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 6
                    width: Math.min(parent.width, 420)
                    spacing: 0

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 56
                        height: 56
                        radius: 16
                        color: Theme.alpha(Theme.positive, 0.12)

                        Icon {
                            anchors.centerIn: parent
                            name: "check"
                            size: 24
                            color: Theme.positive
                        }
                    }
                    Item { width: 1; height: 14 }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTr("Ready to play with everyone again.")
                        color: Theme.textMuted
                    }
                    Item { width: 1; height: 14; visible: doneList.visible }
                    // What happened to things of your own comes first in this list.
                    Label {
                        id: doneList
                        objectName: "packDoneList"
                        readonly property var lines: dialog.pack && dialog.pack.lastChangelog.length > 0 ? dialog.pack.lastChangelog.split("\n") : []
                        visible: lines.length > 0
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: lines.slice(0, 4).concat(lines.length > 4 ? [qsTr("and %1 more").arg(lines.length - 4)] : []).join("\n")
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 8

                    Button {
                        text: qsTr("Close")
                        onClicked: dialog.close()
                    }
                    Button {
                        objectName: "packPlay"
                        visible: dialog.instance !== null
                        variant: "primary"
                        iconName: "play"
                        text: qsTr("Play")
                        onClicked: {
                            Library.launch(dialog.instance)
                            dialog.close()
                        }
                    }
                }
            }

            // Leave
            Item {
                anchors.fill: parent
                visible: dialog.view === "leave"

                Label {
                    width: parent.width
                    text: dialog.pack && dialog.pack.ownerName.length > 0 ? qsTr("To come back you need a new invite from %1.").arg(dialog.pack.ownerName) : qsTr("To come back you need a new invite from the owner.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                }
                Row {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    spacing: 8

                    Button {
                        text: qsTr("Stay")
                        onClicked: dialog.view = "review"
                    }
                    Button {
                        objectName: "packLeaveConfirm"
                        variant: "danger"
                        iconName: "log-out"
                        text: qsTr("Leave pack")
                        onClicked: {
                            const name = dialog.pack.name
                            const gone = dialog.pack
                            dialog.close()
                            Sharing.leave(gone)
                            App.toast("info", qsTr("You left %1").arg(name), qsTr("The instance is still in your library."))
                        }
                    }
                }
            }
        }
    }
}
