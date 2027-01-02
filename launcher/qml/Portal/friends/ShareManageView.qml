import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Format.js" as Format

// An instance that is already shared, from the owner's side: send an update,
// see how every member is doing, bring more people in, or stop sharing. The
// Members tab is a health board: which version each person is on, when they
// last played, and whether their last launch crashed. Crash information comes
// only from members who chose to share it (see SharedPack.members).
Item {
    id: view

    property var pack: null
    property string tab: "update"   // update, members, invite
    // Set after a push so the empty Update tab can say it went out.
    property bool justPushed: false
    // The member whose crash is open, "" for the board.
    property string detailId: ""

    signal stopRequested()
    signal finished()
    signal instanceRequested()
    signal chooseRequested()

    readonly property int memberCount: pack ? pack.members.length : 0
    readonly property int otherCount: Math.max(0, memberCount - 1)
    // Which version a member runs, when they last played and whether it crashed are things nobody
    // reports back, so without them the Members tab is a plain list of who is in the pack.
    readonly property bool board: Sharing.capabilities.memberVersions
    readonly property bool pushing: pack !== null && pack.busy === "pushing"
    readonly property int newUploads: pack ? pack.changes.added.filter(a => a.source === "upload").length : 0
    readonly property var health: pack ? pack.health : null
    readonly property string healthTone: Social.healthTone(health)
    readonly property color healthInk: healthTone === "crashed" ? Theme.danger : healthTone === "behind" ? Theme.warning : Theme.positive
    readonly property var detailMember: pack && detailId.length > 0 ? (pack.members.find(m => m.userId === detailId) ?? null) : null
    readonly property bool showDetail: detailMember !== null && detailMember.crash !== null && detailMember.crash !== undefined
    property string confirmingId: ""

    // What the board says about one member's last launch.
    function launchInfo(m) {
        if (m.crash)
            return { tone: "bad", title: qsTr("Crashed on version %1").arg(m.crash.version),
                     detail: m.crash.suspect.length > 0 ? qsTr("Suspect: %1 %2").arg(m.crash.suspect).arg(m.crash.suspectVersion) : qsTr("No single mod found") }
        if (!m.shares)
            return { tone: "dim", title: qsTr("Crashes not shared"), detail: qsTr("They have not turned it on") }
        if (m.version > 0 && m.version < pack.version)
            return { tone: "dim", title: qsTr("Not on version %1 yet").arg(pack.version), detail: qsTr("Nothing to report") }
        return { tone: "good", title: qsTr("No crash"), detail: m.lastPlayed > 0 ? qsTr("Last launch was fine") : qsTr("Has not played yet") }
    }

    // Problems first, then the rest by who played last; you are last.
    readonly property var people: {
        if (!pack)
            return []
        const rank = m => m.role === "owner" ? 9 : m.crash ? 0 : (m.version > 0 && m.version < pack.version) ? 1 : 2
        const sorted = pack.members.slice().sort((a, b) => rank(a) !== rank(b) ? rank(a) - rank(b) : (b.lastPlayed || 0) - (a.lastPlayed || 0))
        const out = []
        for (const m of sorted) {
            out.push({ kind: "member", userId: m.userId, name: m.name, avatar: String(m.avatar), role: m.role, you: m.you, via: m.via,
                       version: m.version || 0, behind: m.version > 0 ? Math.max(0, pack.version - m.version) : 0, lastPlayed: m.lastPlayed || 0,
                       crash: m.crash || null, launch: m.role === "owner" ? null : launchInfo(m), sentAt: 0 })
        }
        if (pack.pending.length > 0)
            out.push({ kind: "header", userId: "", name: qsTr("Invited, not joined yet"), avatar: "", role: "", you: false, via: "", version: 0, behind: 0, lastPlayed: 0, crash: null, launch: null, sentAt: 0 })
        for (const p of pack.pending)
            out.push({ kind: "pending", userId: p.userId, name: p.name, avatar: String(p.avatar), role: "", you: false, via: "", version: 0, behind: 0, lastPlayed: 0, crash: null, launch: null, sentAt: p.sentAt, accepted: p.accepted === true })
        return out
    }

    onPackChanged: {
        justPushed = false
        confirmingId = ""
        detailId = ""
    }

    function push() {
        if (!pack || pack.changeCount === 0 || pushing)
            return
        Sharing.push(pack, Sharing.capabilities.changelog ? changelog.text.trim() : "")
        justPushed = true
        changelog.clear()
    }

    Tabs {
        id: tabs
        objectName: "shareTabs"
        visible: !view.showDetail
        width: parent.width
        current: view.tab
        tabs: [
            { key: "update", label: qsTr("Update"), icon: "arrow-up-from-line", count: view.pack && view.pack.changeCount > 0 ? view.pack.changeCount : undefined },
            // Everyone but you, the same number the title and the board give.
            { key: "members", label: qsTr("Members"), icon: "users", count: view.otherCount > 0 ? view.otherCount : undefined },
            { key: "invite", label: qsTr("Invite"), icon: "send", count: undefined }
        ]
        onPicked: key => view.tab = key
    }

    // Files that look like they hold a password never went out. The owner sees which, and may send them.
    SettingsNote {
        id: heldNote
        objectName: "shareHeld"

        readonly property var files: view.pack ? view.pack.held : []

        visible: !view.showDetail && view.tab === "update" && files.length > 0 && !view.pushing
        anchors.top: tabs.bottom
        anchors.topMargin: 14
        tone: "warning"
        text: files.length === 0 ? "" : files.length === 1 ? qsTr("%1 stays on this PC. %2.").arg(files[0].path).arg(files[0].why)
            : qsTr("%Ln config files stay on this PC, because they look like they hold passwords or keys: %1", "", files.length).arg(files.slice(0, 3).map(file => file.path).join(", ") + (files.length > 3 ? ", …" : ""))
        actionText: files.length === 1 ? qsTr("Send it anyway") : qsTr("Send them anyway")
        actionName: "shareHeldSend"
        onTriggered: {
            Sharing.letHeldGo(view.pack)
            Sharing.push(view.pack, Sharing.capabilities.changelog ? changelog.text.trim() : "")
            view.justPushed = true
            changelog.clear()
        }
    }

    Item {
        id: content
        visible: !view.showDetail
        anchors.top: heldNote.visible ? heldNote.bottom : tabs.bottom
        anchors.topMargin: 16
        anchors.bottom: footer.top
        anchors.bottomMargin: 16
        width: parent.width

        // Update: what changed since the last push, a note, and the button.
        Item {
            anchors.fill: parent
            visible: view.tab === "update"

            Button {
                id: chooseButton
                objectName: "shareChoose"
                z: 1
                visible: view.pack !== null && !view.pushing
                anchors.right: parent.right
                y: Math.round((changesTitle.height - height) / 2)
                size: "sm"
                iconName: "sliders-horizontal"
                text: qsTr("Choose mods")
                onClicked: view.chooseRequested()
            }

            // Changes to send
            Item {
                anchors.fill: parent
                visible: view.pack !== null && view.pack.changeCount > 0 && !view.pushing

                Label {
                    id: changesTitle
                    text: !view.pack ? "" : !view.pack.changesKnown ? qsTr("Changed since version %1").arg(view.pack.version) : qsTr("%Ln changes since version %1", "", view.pack.changeCount).arg(view.pack.version)
                    role: "title"
                }
                Label {
                    anchors.right: parent.right
                    anchors.rightMargin: chooseButton.width + 12
                    anchors.baseline: changesTitle.baseline
                    text: view.pack && view.pack.lastPush > 0 ? qsTr("Last pushed %1").arg(Social.ago(view.pack.lastPush)) : ""
                    role: "small"
                    color: Theme.textDim
                }

                Label {
                    visible: view.pack !== null && !view.pack.changesKnown
                    anchors.top: changesTitle.bottom
                    anchors.topMargin: 12
                    width: parent.width
                    text: qsTr("This instance has changed since the last push. Portal has no list of what was in that push, so it can't show the changes. Pushing sends the instance as it is now.")
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.35
                }

                // As tall as a whole number of rows fits, so no row rests cut off.
                Rectangle {
                    id: diffFrame
                    visible: view.pack !== null && view.pack.changesKnown

                    readonly property real room: (uploadNote.visible ? uploadNote.y : changelog.y) - 10 - y

                    anchors.top: changesTitle.bottom
                    anchors.topMargin: 12
                    width: parent.width
                    height: Math.max(Math.min(3 * 34, diffList.height), diffGuard.fit(room - 10)) + 10
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Flickable {
                        id: diffScroll
                        objectName: "shareDiff"
                        anchors.fill: parent
                        anchors.margins: 5
                        clip: true
                        contentHeight: diffList.height
                        boundsBehavior: Flickable.StopAtBounds

                        SmoothWheel {
                            id: diffWheel
                            flickable: diffScroll
                            step: 68
                        }

                        ScrollGuard {
                            id: diffGuard
                            flickable: diffScroll
                            rowHeight: 34
                            wheel: diffWheel
                        }

                        ScrollBar.vertical: ScrollBar {
                            persistent: true
                        }

                        ShareDiffList {
                            id: diffList
                            width: parent.width
                            changes: view.pack ? view.pack.changes : null
                        }
                    }
                }

                Row {
                    id: uploadNote
                    visible: view.newUploads > 0
                    anchors.bottom: changelog.top
                    anchors.bottomMargin: 10
                    width: parent.width
                    height: visible ? 18 : 0
                    spacing: 8

                    Icon {
                        name: "info"
                        size: 14
                        color: Theme.warning
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        width: parent.width - 22
                        text: qsTr("%Ln new files are not on Modrinth. Members are asked before they are added.", "", view.newUploads)
                        role: "small"
                        color: Theme.textMuted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                ShareTextArea {
                    id: changelog
                    // Modrinth carries no note with a version, so there is nowhere for one to go.
                    visible: Sharing.capabilities.changelog
                    objectName: "shareChangelog"
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: visible ? 66 : 0
                    placeholderText: qsTr("Tell members what changed. They see this before the update is applied.")
                }
            }

            // Sending
            Column {
                visible: view.pushing
                anchors.centerIn: parent
                width: Math.min(parent.width, 420)
                spacing: 12

                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: view.pack ? view.pack.stage : ""
                    role: "title"
                }
                ProgressBar {
                    width: parent.width
                    height: 6
                    value: view.pack ? view.pack.progress : 0
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Members do not need to do anything yet.")
                    role: "small"
                    color: Theme.textMuted
                }
            }

            // Nothing to send
            Column {
                visible: view.pack !== null && view.pack.changeCount === 0 && !view.pushing
                anchors.centerIn: parent
                width: Math.min(parent.width, 440)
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
                Item { width: 1; height: 16 }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: !view.pack ? "" : view.justPushed ? qsTr("Version %1 is out").arg(view.pack.version) : qsTr("Nothing new to push")
                    role: "heading"
                }
                Item { width: 1; height: 8 }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: !view.pack ? "" : view.justPushed
                        ? qsTr("All %Ln members get it the next time they start the pack.", "", view.otherCount)
                        : view.pack.lastPush > 0 ? qsTr("Nothing has changed since version %1, pushed %2. Change the mods in this instance, then come back here to send them out.").arg(view.pack.version).arg(Social.ago(view.pack.lastPush)) : qsTr("Nothing has changed since version %1. Change the mods in this instance, then come back here to send them out.").arg(view.pack.version)
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.35
                }
            }
        }

        // Members: the health board
        Item {
            id: board
            anchors.fill: parent
            visible: view.tab === "members"

            Item {
                id: boardHead
                width: parent.width
                height: 36

                Row {
                    x: 4
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Icon {
                        visible: view.board && view.health !== null && view.health.total > 0
                        name: view.healthTone === "good" ? "check" : "triangle-alert"
                        size: 16
                        color: view.healthInk
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        objectName: "boardSummary"
                        text: view.health === null ? "" : !view.pack.membersKnown ? qsTr("Loading members") : view.health.total === 0 ? qsTr("Nobody has joined yet") : view.board ? Social.healthLine(view.health) : qsTr("%Ln people and you", "", view.otherCount)
                        role: "title"
                        color: !view.board || view.healthTone === "good" ? Theme.text : view.healthInk
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Label {
                        visible: view.board && view.health !== null && view.health.silent > 0 && view.health.total > 0
                        text: view.health ? qsTr("%Ln members do not share crashes", "", view.health.silent) : ""
                        role: "small"
                        color: Theme.textDim
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    IconButton {
                        extent: 26
                        iconSize: 14
                        iconName: "info"
                        visible: view.board
                        tip: qsTr("Crash summaries only come from members who turned them on in their update window.")
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            // Whole rows only: with 20 people it shows as many as fit and scrolls
            // a row at a time, never resting with one cut off.
            ListView {
                id: memberList
                objectName: "shareMembers"
                anchors.top: boardHead.bottom
                anchors.topMargin: 6
                width: parent.width
                height: memberGuard.fit(board.height - boardHead.height - 6)
                clip: true
                model: view.people
                boundsBehavior: Flickable.StopAtBounds
                // The buttons in the rows take the keyboard; the arrows go from one to the next, not to the list.
                keyNavigationEnabled: false

                SmoothWheel {
                    id: memberWheel
                    flickable: memberList
                    step: 104
                }

                ScrollGuard {
                    id: memberGuard
                    flickable: memberList
                    rowHeight: 52
                    wheel: memberWheel
                }

                ScrollBar.vertical: ScrollBar {
                    persistent: true
                }

                delegate: Item {
                    id: person

                    required property var modelData
                    required property int index
                    readonly property bool confirming: view.confirmingId === modelData.userId && modelData.kind === "member"
                    readonly property var friend: modelData.userId.length > 0 ? Friends.byId(modelData.userId) : null
                    readonly property bool others: modelData.kind === "member" && modelData.role !== "owner"
                    readonly property bool crashed: others && modelData.crash !== null
                    readonly property var launch: modelData.launch
                    readonly property color launchInk: !launch ? Theme.textDim : launch.tone === "bad" ? Theme.danger : launch.tone === "good" ? Theme.positive : Theme.textMuted

                    width: memberList.width
                    height: 52

                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.name
                    Accessible.description: view.board && launch ? launch.title : ""

                    Label {
                        visible: person.modelData.kind === "header"
                        x: 4
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        text: person.modelData.name
                        role: "title"
                    }

                    Rectangle {
                        visible: person.modelData.kind !== "header"
                        anchors.fill: parent
                        anchors.topMargin: 1
                        anchors.bottomMargin: 1
                        anchors.rightMargin: 10
                        radius: Theme.radius
                        color: person.confirming ? Theme.alpha(Theme.danger, 0.08) : personHover.hovered || Pad.within(person) ? Theme.raised : "transparent"
                    }
                    HoverHandler {
                        id: personHover
                    }

                    FriendAvatar {
                        visible: person.modelData.kind !== "header"
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        size: 32
                        name: person.modelData.name
                        image: person.modelData.avatar
                        presence: person.modelData.you ? "online" : person.friend ? person.friend.presence : ""
                        opacity: person.modelData.kind === "pending" ? 0.6 : 1
                    }

                    // Normal row
                    Item {
                        visible: person.modelData.kind !== "header" && !person.confirming
                        anchors.fill: parent

                        Label {
                            id: personName
                            x: 52
                            y: 8
                            width: Math.min(implicitWidth, 186 - (person.modelData.you ? 30 : 0))
                            text: person.modelData.name
                            role: "strong"
                            font.weight: Font.DemiBold
                            color: person.modelData.kind === "pending" ? Theme.textMuted : Theme.text
                        }
                        Label {
                            visible: person.modelData.you
                            anchors.left: personName.right
                            anchors.leftMargin: 6
                            anchors.baseline: personName.baseline
                            text: qsTr("you")
                            role: "small"
                            color: Theme.textDim
                        }
                        Label {
                            x: 52
                            y: 28
                            width: 186
                            text: {
                                const m = person.modelData
                                if (m.kind === "pending" && m.accepted)
                                    return qsTr("Accepted your invite")
                                if (m.kind === "pending")
                                    return qsTr("Invited %1").arg(Social.ago(m.sentAt))
                                if (m.role === "owner")
                                    return qsTr("Shares this pack")
                                if (view.board)
                                    return m.lastPlayed > 0 ? qsTr("Played %1").arg(Social.ago(m.lastPlayed)) : qsTr("Has not played yet")
                                // What is known about them as a friend, when they are one.
                                const f = person.friend
                                return !f ? qsTr("Member") : f.presence === "playing" ? qsTr("Playing %1").arg(f.playing) : f.presence === "online" ? qsTr("Online") : qsTr("Member")
                            }
                            role: "small"
                            color: Theme.textDim
                        }

                        // Which version, and how far behind
                        Item {
                            visible: person.others && view.board
                            x: 250
                            width: 104
                            height: parent.height

                            Label {
                                y: 8
                                width: parent.width
                                text: person.modelData.version > 0 ? qsTr("Version %1").arg(person.modelData.version) : qsTr("Version unknown")
                                role: "strong"
                                tabular: true
                            }
                            Label {
                                y: 28
                                width: parent.width
                                text: person.modelData.behind > 0 ? qsTr("Behind by %1").arg(person.modelData.behind) : qsTr("Up to date")
                                role: "small"
                                color: person.modelData.behind > 0 ? Theme.warning : Theme.textDim
                            }
                        }

                        // Whether the last launch crashed, and the suspect
                        Item {
                            visible: person.others && view.board
                            x: 362
                            width: person.crashed ? 146 : 280
                            height: parent.height

                            Label {
                                y: 8
                                width: parent.width
                                text: person.launch ? person.launch.title : ""
                                role: "strong"
                                color: person.launchInk
                            }
                            Label {
                                y: 28
                                width: parent.width
                                text: person.launch ? person.launch.detail : ""
                                role: "small"
                                color: Theme.textDim
                            }
                        }

                        Rectangle {
                            visible: person.modelData.role === "owner"
                            anchors.right: parent.right
                            anchors.rightMargin: 22
                            anchors.verticalCenter: parent.verticalCenter
                            width: ownerTag.implicitWidth + 10
                            height: 16
                            radius: 4
                            color: Theme.accentWash

                            Label {
                                id: ownerTag
                                anchors.centerIn: parent
                                text: qsTr("Owner")
                                role: "meta"
                                color: Theme.accentText
                            }
                        }
                        Button {
                            visible: person.crashed
                            objectName: "memberCrash-" + person.modelData.userId
                            anchors.right: moreButton.left
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            text: qsTr("See what went wrong")
                            Accessible.name: qsTr("See what went wrong for %1").arg(person.modelData.name)
                            onClicked: view.detailId = person.modelData.userId
                        }
                        IconButton {
                            id: moreButton
                            visible: person.others
                            objectName: "memberMore-" + person.modelData.userId
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            extent: 30
                            iconName: "ellipsis"
                            tip: qsTr("More for %1").arg(person.modelData.name)
                            onClicked: {
                                memberMenu.member = person.modelData
                                memberMenu.popup(moreButton, moreButton.width - memberMenu.width, moreButton.height + 4)
                            }
                        }
                        Button {
                            visible: person.modelData.kind === "pending"
                            anchors.right: parent.right
                            anchors.rightMargin: 18
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Cancel invite")
                            Accessible.name: qsTr("Cancel the invite to %1").arg(person.modelData.name)
                            onClicked: Sharing.cancelInvite(view.pack, person.modelData.userId)
                        }
                    }

                    // Asking before a member is removed, in the row itself
                    Item {
                        visible: person.confirming
                        anchors.fill: parent

                        Label {
                            x: 52
                            y: 8
                            width: parent.width - 52 - 190
                            text: qsTr("Remove %1 from this pack?").arg(person.modelData.name)
                            role: "strong"
                            font.weight: Font.DemiBold
                        }
                        Label {
                            x: 52
                            y: 28
                            width: parent.width - 52 - 190
                            text: qsTr("They keep their copy and worlds, but stop getting your updates.")
                            role: "small"
                            color: Theme.textMuted
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.rightMargin: 18
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Button {
                                size: "sm"
                                text: qsTr("Cancel")
                                onClicked: view.confirmingId = ""
                            }
                            Button {
                                objectName: "memberRemoveConfirm"
                                size: "sm"
                                variant: "danger"
                                text: qsTr("Remove")
                                onClicked: {
                                    Sharing.removeMember(view.pack, person.modelData.userId)
                                    view.confirmingId = ""
                                }
                            }
                        }
                    }
                }
            }

            Menu {
                id: memberMenu

                property var member: null

                MenuItem {
                    objectName: "memberRemove"
                    text: qsTr("Remove from pack")
                    iconName: "user-minus"
                    destructive: true
                    onTriggered: view.confirmingId = memberMenu.member.userId
                }
            }
        }

        // Invite
        Loader {
            anchors.fill: parent
            active: view.tab === "invite" && view.pack !== null
            sourceComponent: ShareInvitePane {
                pack: view.pack
                showJoined: false
            }
        }
    }

    Item {
        id: footer
        visible: !view.showDetail
        anchors.bottom: parent.bottom
        width: parent.width
        height: Theme.controlHeight

        // Long words need more than the line has: then Close goes first (the window has its x), then "Manage together"
        // keeps its picture only.
        FontMetrics {
            id: footerMetrics
            font: footerSample.font
        }
        Label {
            id: footerSample
            visible: false
            role: "strong"
        }
        readonly property real closeRoom: footerMetrics.advanceWidth(qsTr("Close")) + 26 + 8
        readonly property real crewWord: crewButton.visible ? footerMetrics.advanceWidth(qsTr("Manage together")) + 7 + 26 - 16 : 0
        readonly property real spare: width - stopButton.implicitWidth - 16 - (crewButton.visible ? Theme.controlHeight : 0) - (pushButton.visible ? pushButton.implicitWidth + 8 : 0)

        Button {
            id: stopButton
            objectName: "shareStop"
            variant: "ghost"
            iconName: "circle-x"
            text: qsTr("Stop sharing")
            enabled: !view.pushing
            onClicked: view.stopRequested()
        }
        Row {
            anchors.right: parent.right
            spacing: 8

            Button {
                id: crewButton
                objectName: "shareCrew"
                visible: Crew.available && view.pack !== null
                iconName: "users"
                text: footer.spare >= footer.crewWord ? qsTr("Manage together") : ""
                tip: text.length > 0 ? "" : qsTr("Manage together")
                onClicked: {
                    const id = view.pack.packId
                    view.finished()
                    ShareFlow.showCrew(id, "changes")
                }
            }
            Button {
                objectName: "shareClose"
                visible: footer.spare >= footer.crewWord + footer.closeRoom
                text: qsTr("Close")
                onClicked: view.finished()
            }
            Button {
                id: pushButton
                objectName: "sharePush"
                visible: view.tab === "update" && view.pack !== null && (view.pack.changeCount > 0 || view.pushing)
                variant: "primary"
                iconName: "arrow-up-from-line"
                busy: view.pushing
                text: qsTr("Push update to %Ln members", "", view.otherCount)
                onClicked: view.push()
            }
        }
    }

    // What went wrong for one member, in plain words.
    Item {
        id: detail
        objectName: "crashDetail"
        anchors.fill: parent
        visible: view.showDetail

        readonly property var member: view.detailMember
        readonly property var crash: member ? member.crash : null
        readonly property bool known: crash !== null && crash.suspect.length > 0
        readonly property string advice: {
            if (!crash || !view.pack)
                return ""
            if (known) {
                const fix = view.pack.changes.updated.find(u => u.name === crash.suspect)
                if (fix)
                    return qsTr("Your unpushed changes already move %1 from %2 to %3. Push them, then ask %4 to start the pack again.").arg(crash.suspect).arg(fix.from).arg(fix.to).arg(member.name)
                return qsTr("Try %1 in your own instance. If it runs for you, ask %2 to send the crash report from the Logs tab of their instance.").arg(crash.suspect).arg(member.name)
            }
            return qsTr("Nothing points at one mod. Ask %1 to send the crash report from the Logs tab of their instance, and check how much memory their copy has.").arg(member.name)
        }

        Button {
            id: backButton
            objectName: "crashBack"
            variant: "ghost"
            size: "sm"
            iconName: "arrow-left"
            text: qsTr("Members")
            onClicked: view.detailId = ""
        }

        Flickable {
            id: detailScroll
            anchors.top: backButton.bottom
            anchors.topMargin: 10
            anchors.bottom: detailFooter.top
            anchors.bottomMargin: 16
            width: parent.width
            clip: true
            contentHeight: detailColumn.height
            boundsBehavior: Flickable.StopAtBounds

            SmoothWheel {
                flickable: detailScroll
            }

            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            Column {
                id: detailColumn
                width: parent.width - 12
                spacing: 16

                Row {
                    spacing: 12

                    FriendAvatar {
                        size: 40
                        name: detail.member ? detail.member.name : ""
                        image: detail.member ? String(detail.member.avatar) : ""
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Column {
                        spacing: 2
                        anchors.verticalCenter: parent.verticalCenter

                        Label {
                            text: detail.crash ? qsTr("%1's game crashed on version %2").arg(detail.member.name).arg(detail.crash.version) : ""
                            role: "heading"
                        }
                        Label {
                            text: detail.crash ? qsTr("%1, %2 after it started").arg(Format.ago(detail.crash.when)).arg(Social.span(detail.crash.afterSeconds)) : ""
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: detailCard.height + 36
                    radius: Theme.radiusLg
                    color: Theme.window
                    border.width: 1
                    border.color: Theme.line

                    Column {
                        id: detailCard
                        x: 20
                        y: 18
                        width: parent.width - 40
                        spacing: 16

                        Column {
                            width: parent.width
                            spacing: 6

                            Label {
                                text: qsTr("What happened")
                                role: "title"
                            }
                            Label {
                                width: parent.width
                                text: detail.crash ? detail.crash.cause : ""
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.35
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }

                        Column {
                            width: parent.width
                            spacing: 8

                            Label {
                                text: qsTr("Likely cause")
                                role: "title"
                            }
                            Row {
                                spacing: 10

                                PixelGlyph {
                                    visible: detail.known
                                    width: 32
                                    height: 32
                                    cornerRadius: 8
                                    name: detail.known ? detail.crash.suspect : ""
                                }
                                Rectangle {
                                    visible: !detail.known
                                    width: 32
                                    height: 32
                                    radius: 8
                                    color: Theme.raised
                                    border.width: 1
                                    border.color: Theme.line

                                    Icon {
                                        anchors.centerIn: parent
                                        name: "circle-help"
                                        size: 16
                                        color: Theme.textDim
                                    }
                                }
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 1

                                    Label {
                                        text: detail.known ? detail.crash.suspect : qsTr("No single mod stands out")
                                        role: "strong"
                                    }
                                    Label {
                                        text: detail.known ? qsTr("Version %1 in this pack").arg(detail.crash.suspectVersion) : qsTr("The crash report does not point at one mod.")
                                        role: "small"
                                        color: Theme.textDim
                                    }
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }

                        Column {
                            width: parent.width
                            spacing: 6

                            Label {
                                text: qsTr("What you can do")
                                role: "title"
                            }
                            Label {
                                width: parent.width
                                text: detail.advice
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                                lineHeight: 1.35
                            }
                        }
                    }
                }

                Row {
                    width: parent.width
                    spacing: 8

                    Icon {
                        name: "shield-check"
                        size: 14
                        color: Theme.textDim
                        y: 1
                    }
                    Label {
                        width: parent.width - 22
                        text: detail.member ? qsTr("%1 chose to share crash summaries with you. You see the version, the time, the likely mod and this explanation. Logs and files stay on their PC.").arg(detail.member.name) : ""
                        role: "small"
                        color: Theme.textDim
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
            }
        }

        Item {
            id: detailFooter
            anchors.bottom: parent.bottom
            width: parent.width
            height: Theme.controlHeight

            Row {
                anchors.right: parent.right
                spacing: 8

                Button {
                    text: qsTr("Close")
                    onClicked: view.finished()
                }
                Button {
                    objectName: "crashOpenInstance"
                    variant: "primary"
                    iconName: "arrow-up-right"
                    text: qsTr("Open your instance")
                    onClicked: view.instanceRequested()
                }
            }
        }
    }
}
