import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Social.js" as Social
import "WorldWords.js" as Words

// One world friends keep going together: who is in it and what each may do, how far everybody's copy is, and the
// evenings to go back to. The same window makes a world of your own into one, and shows what a friend offers.
Dialog {
    id: dialog

    property string worldId: ""
    // A world of the player's own that is to become one: { folder, name, size }. Null for one that is.
    property var fresh: null
    property string instanceId: ""
    // What was chosen for each friend before there is a world to say it about: { id: "play"|"carry" }
    property var picks: ({})
    property string problem: ""
    property bool working: false
    // The world it is sharing right now has an ID of its own already. Empty until it does, and what is said at once is
    // said without one.
    property string sharingId: ""
    // It goes on by itself, and this is what it waits for.
    readonly property string waiting: making && working && sharingId.length > 0 && SharedWorlds.revision >= 0 ? SharedWorlds.world(sharingId).problem || "" : ""
    property var evenings: []
    property string filter: ""

    signal askRequested(string id, string kind, var extra)

    readonly property var world: worldId.length > 0 && SharedWorlds.revision >= 0 ? SharedWorlds.world(worldId) : ({})
    readonly property bool there: world.id !== undefined
    readonly property bool making: fresh !== null
    readonly property bool offered: there && world.state === "offered"
    readonly property bool mayChange: making || (there && world.mine && world.state !== "over")
    readonly property int picked: Object.keys(picks).length
    readonly property bool anyCarries: making ? Object.values(picks).indexOf("carry") >= 0 : there && world.people.some(p => p.carries && !p.owner)
    readonly property var people: {
        if (!opened && !visible)
            return []
        SharedWorlds.revision
        const needle = filter.trim().toLowerCase()
        if (mayChange)
            return SharedWorlds.friendsFor(worldId).filter(p => needle.length === 0 || p.name.toLowerCase().indexOf(needle) >= 0)
        return there ? world.people : []
    }

    // It went away while the window was open: taken off the list, or ended somewhere else.
    onThereChanged: if (!there && !making && opened) close()

    function show(id) {
        fresh = null
        worldId = id
        begin()
        SharedWorlds.askPast(id)
    }
    function make(instance, entry) {
        worldId = ""
        instanceId = instance
        fresh = { folder: entry.folder, name: entry.name, size: entry.size }
        // They only come in; carrying it on is for the player to choose, and nothing is sent before the button.
        const chosen = {}
        for (const id of entry.people || [])
            chosen[id] = "play"
        picks = chosen
        begin()
    }
    function begin() {
        problem = ""
        working = false
        sharingId = ""
        evenings = []
        filter = ""
        search.text = ""
        open()
    }
    function mayOf(person) {
        return making ? (picks[person.id] || "") : person.may
    }
    function choose(person, may) {
        problem = ""
        if (making) {
            const next = Object.assign({}, picks)
            if (may.length > 0)
                next[person.id] = may
            else
                delete next[person.id]
            picks = next
        } else if (may.length > 0) {
            SharedWorlds.let(worldId, person.id, may === "carry")
        } else {
            SharedWorlds.unlet(worldId, person.id)
        }
    }

    // Whether an answer is for what this window shows. The others are somebody else's to say.
    function heard(id, what, problem) {
        if (!opened)
            return false
        if (making) {
            if (what !== "share" || !working || id !== sharingId)
                return false
            working = false
            if (problem.length > 0) {
                dialog.problem = problem
            } else {
                close()
                App.toast("success", qsTr("%1 is now a shared world").arg(fresh.name),
                          picked === 1 ? qsTr("Your friend can accept or decline.") : qsTr("Your friends can accept or decline."))
            }
            return true
        }
        if (id !== worldId || what === "share")
            return false
        working = false
        dialog.problem = problem
        if (problem.length === 0 && (what === "decline" || what === "end" || what === "agree"))
            close()
        return true
    }

    Connections {
        target: SharedWorlds
        function onPastKnown(id, evenings) {
            if (id === dialog.worldId)
                dialog.evenings = evenings
        }
    }

    objectName: "sharedWorldDialog"
    width: Math.min(560, roomWide - 48)
    title: making ? qsTr("Share %1").arg(fresh.name) : there ? (offered ? qsTr("%1 wants to share %2 with you").arg(world.who).arg(world.name) : world.name) : ""
    subtitle: making ? qsTr("You and your friends take turns hosting the world. The others join whoever has it open, and everyone gets the changes. Only one person can have it open at a time.")
            : !there ? ""
            : offered ? (world.offered === "carry" ? qsTr("You can host it when no one else is playing, or only join when someone has it open.") : qsTr("You can join whenever someone has it open."))
            : Words.state(world) + (Words.detail(world, Date.now(), Format.agoInside).length > 0 ? ". " + Words.detail(world, Date.now(), Format.agoInside) : "")

    Column {
        width: parent ? parent.width : 0
        spacing: 14

        // The place itself, as on its card: a window that opens from a picture opens on it.
        Item {
            id: place
            readonly property bool pictured: dialog.there && String(dialog.world.picture).length > 0
            visible: dialog.there && !dialog.making && (dialog.parent ? dialog.parent.height : 0) >= 640
            width: parent.width
            height: 132

            Loader {
                anchors.fill: parent
                active: place.visible && !place.pictured
                sourceComponent: InstanceArt {
                    layout: "banner"
                    instance: ({ instanceId: dialog.worldId, name: dialog.world.name || "", posterMark: "", cover: "", coverColor: Theme.obsidian })
                }
            }
            Cover {
                anchors.fill: parent
                radius: Theme.radiusLg
                visible: place.pictured
                source: place.pictured ? dialog.world.picture : ""
                pixelated: true
                decodeSize: Qt.size(768, 432)
            }
        }

        // What the two kinds of yes mean, side by side, each with what it costs.
        Column {
            visible: dialog.offered
            width: parent.width
            spacing: 18

            Repeater {
                model: !dialog.offered ? [] : dialog.world.offered === "carry" ? [
                    { icon: "globe", title: qsTr("Join and host"), text: dialog.world.bytes > 0 ? qsTr("You get a copy of the world. It takes about %1 here.").arg(Social.bytes(dialog.world.bytes * 2)) : qsTr("You get a copy of the world. It takes about twice its size here.") },
                    { icon: "door-open", title: qsTr("Only join"), text: qsTr("You join when someone has it open. No copy is saved on this PC.") }
                ] : [{ icon: "door-open", title: qsTr("Join"), text: qsTr("You join when someone has it open. No copy is saved on this PC.") }]

                IconPoint {
                    required property var modelData
                    iconName: modelData.icon
                    title: modelData.title
                    text: modelData.text
                }
            }
        }

        SearchField {
            id: search
            visible: dialog.mayChange && (dialog.filter.length > 0 || dialog.people.length > 8)
            width: parent.width
            placeholderText: qsTr("Find a friend")
            onTextChanged: dialog.filter = text
        }

        Label {
            visible: dialog.mayChange && dialog.people.length === 0
            width: parent.width
            text: dialog.filter.length > 0 ? qsTr("No friend of that name") : qsTr("Add friends on the Friends page first. Only they can be let into a world.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }

        ListView {
            id: list
            objectName: "sharedWorldPeople"
            visible: !dialog.offered && count > 0
            width: parent.width
            readonly property int fits: Math.max(3, Math.min(6, Math.floor((dialog.roomHigh - 480) / 60)))
            height: visible ? Math.min(count, fits) * 60 : 0
            clip: true
            model: dialog.offered ? [] : dialog.people
            interactive: count > fits
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: false
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Members")

            SmoothWheel {
                flickable: list
                enabled: list.interactive
            }
            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            delegate: Item {
                id: row
                required property var modelData
                // How far their copy is, for whoever is in it already.
                readonly property var member: dialog.there ? dialog.world.people.find(p => p.id === modelData.id) ?? null : null
                readonly property string may: dialog.mayChange ? dialog.mayOf(modelData) : ""
                readonly property bool stranger: member !== null && !member.friend

                width: list.width - (list.interactive ? 16 : 0)
                height: 60

                FriendAvatar {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 42
                    name: row.modelData.name
                    minecraftUuid: row.modelData.uuid
                    bust: row.modelData.uuid.length > 0
                }
                Column {
                    x: 56
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 56 - (mayPick.visible ? mayPick.width + 12 : addThem.visible ? addThem.width + 12 : 0)
                    spacing: 2

                    Label {
                        width: parent.width
                        text: row.member && row.member.me ? qsTr("%1 (you)").arg(row.modelData.name) : row.modelData.name
                        role: "title"
                    }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        role: "small"
                        color: row.stranger ? Theme.warning : Theme.textMuted
                        text: row.stranger ? qsTr("Not your friend yet, so you can't join each other")
                            : row.member ? Words.person(row.member, dialog.world.number)
                            : row.may === "carry" ? qsTr("Gets a copy and can host without you") : row.may === "play" ? qsTr("Can join when someone has it open") : ""
                    }
                }
                Select {
                    id: mayPick
                    objectName: "sharedWorldMay-" + row.modelData.id
                    visible: dialog.mayChange
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 156
                    model: [qsTr("No access"), qsTr("Can join"), qsTr("Can host")]
                    currentIndex: row.may === "carry" ? 2 : row.may === "play" ? 1 : 0
                    Accessible.name: qsTr("What %1 can do").arg(row.modelData.name)
                    onActivated: index => {
                        dialog.choose(row.modelData, index === 2 ? "carry" : index === 1 ? "play" : "")
                        // It shows what is in force, and that is what the service says.
                        currentIndex = Qt.binding(() => row.may === "carry" ? 2 : row.may === "play" ? 1 : 0)
                    }
                }
                Button {
                    id: addThem
                    visible: !dialog.mayChange && row.stranger
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "user-plus"
                    text: qsTr("Add")
                    Accessible.name: qsTr("Add %1 as a friend").arg(row.modelData.name)
                    onClicked: Friends.add(row.modelData.name, row.modelData.id)
                }
            }
        }

        // Without it nothing here is broken, only slower: that is said where people are chosen, once.
        Item {
            id: driveHint
            visible: dialog.anyCarries && !dialog.offered && SharedWorlds.drive.offered === true && SharedWorlds.drive.state !== "connected"
                     && (dialog.making || (dialog.there && dialog.world.carries && dialog.world.state !== "over"))
            width: parent.width
            height: Math.max(36, hintText.height)

            Icon {
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                name: "cloud"
                size: 20
                color: Theme.textDim
            }
            Label {
                id: hintText
                x: 56
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 56 - hintGo.width - 12
                text: qsTr("Connect Google Drive so they can play while your PC is off.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Button {
                id: hintGo
                objectName: "sharedWorldDrive"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                text: SharedWorlds.drive.state === "lost" ? qsTr("Connect again") : qsTr("Connect")
                onClicked: ShareFlow.actOnWorld(dialog.worldId, "drive")
            }
        }
        Label {
            visible: dialog.there && !dialog.world.mine && dialog.world.carries && dialog.world.shelfless && SharedWorlds.drive.state === "connected"
            width: parent.width
            text: dialog.there ? qsTr("%1 hasn't connected Google Drive yet. Until then the world only syncs while both PCs are on.").arg(dialog.world.ownerName) : ""
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }

        // Somebody went on without them. The owner can still decide otherwise.
        Column {
            visible: dialog.there && dialog.world.mine && dialog.world.aside.length > 0 && dialog.world.state !== "over"
            width: parent.width
            spacing: 2

            Label {
                text: qsTr("Saves that were left out")
                role: "strong"
                bottomPadding: 4
            }
            Repeater {
                model: dialog.there ? dialog.world.aside.slice(0, 5) : []

                Item {
                    id: left
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: Math.max(44, leftText.height + 12)

                    Icon {
                        x: 11
                        anchors.verticalCenter: parent.verticalCenter
                        name: "undo-2"
                        size: 20
                        color: Theme.textDim
                    }
                    Label {
                        id: leftText
                        x: 56
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 56 - putBack.width - 12
                        text: qsTr("%Ln saves, the last %1", "", left.modelData.saves).arg(Format.agoInside(left.modelData.at))
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Button {
                        id: putBack
                        objectName: left.index === 0 ? "sharedWorldUndo" : "sharedWorldUndo" + left.index
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Restore")
                        enabled: dialog.there && (dialog.world.state === "free" || dialog.world.state === "missing" || dialog.world.state === "getting")
                        onClicked: dialog.askRequested(dialog.worldId, "undo", left.modelData)
                    }
                }
            }
        }

        // Evenings that are on this PC. Going back is the owner's: it changes the world for everybody.
        Column {
            visible: !dialog.making && dialog.there && dialog.world.mine && dialog.world.state !== "over" && dialog.evenings.length > 1
            width: parent.width
            spacing: 2

            Label {
                text: qsTr("Earlier saves")
                role: "heading"
                topPadding: 8
                bottomPadding: 6
            }
            Repeater {
                model: dialog.evenings.slice(1, 4)

                Item {
                    id: evening
                    required property var modelData
                    width: parent.width
                    height: 42

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 11
                        name: "history"
                        size: 20
                        color: Theme.textDim
                    }
                    Label {
                        x: 56
                        width: parent.width - 56 - back.width - 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: evening.modelData.by.length > 0 ? qsTr("%1, %2").arg(Format.ago(evening.modelData.at)).arg(evening.modelData.by) : Format.ago(evening.modelData.at)
                        color: Theme.textMuted
                    }
                    Button {
                        id: back
                        anchors.right: parent.right
                        anchors.rightMargin: -rightPadding
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Restore")
                        enabled: dialog.world.state === "free"
                        onClicked: dialog.askRequested(dialog.worldId, "back", evening.modelData)
                    }
                }
            }
        }
    }

    foot: [
        Label {
            visible: dialog.anyCarries && dialog.mayChange
            width: parent ? parent.width : 0
            text: dialog.making && dialog.fresh.size > 0
                  ? qsTr("Everyone who can host gets a copy of the world and can keep it. It takes about %1 more on this PC.").arg(Social.bytes(dialog.fresh.size))
                  : qsTr("Everyone who can host gets a copy of the world and can keep it.")
            role: "small"
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        },
        Label {
            objectName: "sharedWorldProblem"
            visible: text.length > 0
            width: parent ? parent.width : 0
            text: dialog.problem.length > 0 ? dialog.problem : dialog.waiting
            role: "small"
            color: Theme.danger
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    ]

    actions: [
        Button {
            objectName: "sharedWorldEnd"
            visible: !dialog.making && dialog.there && !dialog.offered && dialog.world.state !== "over"
            variant: "dangerQuiet"
            text: dialog.there && dialog.world.mine ? qsTr("Stop sharing") : qsTr("Leave this world")
            enabled: dialog.there && dialog.world.state !== "open" && dialog.world.state !== "starting" && (dialog.world.state !== "saving" || dialog.world.sharing)
            onClicked: dialog.askRequested(dialog.worldId, dialog.world.mine ? "end" : "leave", null)
        },
        Button {
            visible: dialog.offered
            text: qsTr("No thanks")
            onClicked: SharedWorlds.agree(dialog.worldId, false, false)
        },
        Button {
            visible: dialog.offered
            variant: dialog.offered && dialog.world.offered === "carry" ? "secondary" : "primary"
            text: dialog.offered && dialog.world.offered === "carry" ? qsTr("Only join") : qsTr("Accept")
            onClicked: SharedWorlds.agree(dialog.worldId, true, false)
        },
        Button {
            objectName: "sharedWorldCarry"
            visible: dialog.offered && dialog.world.offered === "carry"
            variant: "primary"
            text: qsTr("Join and host")
            onClicked: SharedWorlds.agree(dialog.worldId, true, true)
        },
        Button {
            visible: !dialog.offered
            text: dialog.making ? qsTr("Cancel") : qsTr("Close")
            onClicked: {
                if (dialog.making && dialog.working)
                    SharedWorlds.unshare(dialog.sharingId)
                dialog.close()
            }
        },
        Button {
            objectName: "sharedWorldShare"
            visible: dialog.making
            variant: "primary"
            iconName: "users"
            busy: dialog.working && dialog.waiting.length === 0
            enabled: dialog.picked > 0 && !dialog.working
            text: qsTr("Share world")
            onClicked: {
                dialog.problem = ""
                dialog.working = true
                dialog.sharingId = ""
                dialog.sharingId = SharedWorlds.share(dialog.instanceId, dialog.fresh.folder, dialog.fresh.name, Object.keys(dialog.picks).map(id => ({ id: id, carries: dialog.picks[id] === "carry" })))
            }
        }
    ]
}
