import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// Saved servers for this instance, pinged live, one click from joining.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var servers: host.detail.servers
    // Set by the page: rows come once the tab is finished, and leave before it does (see InstancePage).
    property bool built: false
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    readonly property bool wide: Object.keys(pictures).length > 0 && host.usable > 640
    readonly property int rowHeight: wide ? 88 : 68
    // Friends by their name in the game, for the rows that say who is on.
    readonly property var friends: {
        const out = {}
        for (const f of Friends.all)
            if (String(f.minecraftName || "").length > 0)
                out[String(f.minecraftName).toLowerCase()] = f.name && f.name !== f.minecraftName ? qsTr("%1 (%2)").arg(f.name).arg(f.minecraftName) : f.minecraftName
        return out
    }
    readonly property int known: servers.all.filter(s => s.status !== "pinging").length
    property int cursor: -1

    // The servers are only asked while this tab exists and the page is on screen.
    readonly property bool asking: host.active
    onAskingChanged: servers.active = asking
    Component.onCompleted: servers.active = asking
    Component.onDestruction: servers.active = false
    Connections {
        target: Connection
        function onCameBack() {
            if (tab.asking)
                tab.servers.refresh()
        }
    }

    function edit(server) {
        editor.server = server
        editor.open()
    }

    // It goes at once and can be taken back, to the place it had.
    function remove(server) {
        const called = String(server.name).trim()
        // What the game calls every server until someone names it says nothing.
        const name = called.length === 0 || called === "Minecraft Server" ? server.address : called
        const from = servers
        const token = from.remove(server)
        if (token > 0)
            host.offerJoined("servers", many => many === 1 ? qsTr("Removed %1").arg(name) : qsTr("Removed %Ln servers", "", many), () => from.putBack(token))
    }

    // What was photographed on each server, by the address it goes by in the log. Before 1.17 the game wrote the port it was
    // led to even when the address has none: that is the server's own when nothing else is on that address.
    readonly property bool writesLedPort: /^1\.([0-9]|1[0-6])(\D|$)/.test(inst ? inst.mcVersion : "")
    readonly property var shots: host.detail.screenshots
    readonly property var pictures: {
        const byKey = {}
        for (const p of shots.places)
            if (p.kind === "server")
                byKey[p.key] = p
        const keys = servers.all.map(s => shots.serverKey(s.address))
        const out = {}
        for (let i = 0; i < keys.length; i++) {
            let place = byKey[keys[i]]
            if (!place && writesLedPort) {
                const led = Object.keys(byKey).filter(k => k.startsWith(keys[i] + ":"))
                if (led.length === 1 && !keys.some(k => k.startsWith(keys[i] + ":")))
                    place = byKey[led[0]]
            }
            if (place)
                out[servers.all[i].serverId] = place
        }
        return out
    }

    // What stands in for those without a picture, by address. What the game calls every server until someone names it
    // says nothing about where it goes.
    readonly property var scenes: InstanceWords.scenesFor(servers.all.map(s => ({ id: s.address, name: /^(Minecraft Server)?$/.test(String(s.name).trim()) ? s.address : s.name })), Scenes)

    // A row on its way to another place: which one, and before which row it would go. Saved once, when it is let go.
    // Known by its id: the list can change under the pointer.
    property string carriedId: ""
    readonly property int carried: carriedId.length > 0 ? servers.all.findIndex(s => s.serverId === carriedId) : -1
    property int gap: -1
    Connections {
        target: tab.servers
        // Changed by the game or another program: the row under the pointer is made anew, and nobody would let go of it.
        function onAllChanged() {
            tab.carriedId = ""
            tab.gap = -1
            // After the last row is gone, the one above it is the last.
            tab.cursor = Math.min(tab.cursor, tab.servers.all.length - 1)
        }
    }
    property real carryY: 0
    function carryTo(y) {
        carryY = y
        const at = list.contentItem.mapFromItem(null, 0, y).y
        gap = Math.max(0, Math.min(servers.all.length, Math.round(at / rowHeight)))
    }
    function drop() {
        const from = carried
        const to = gap > from ? gap - 1 : gap
        carriedId = ""
        gap = -1
        if (from >= 0 && to >= 0 && to !== from)
            moveRow(from, to)
    }
    // At the edges of the list a row that is being carried moves the list along.
    Timer {
        readonly property real up: tab.host.inset + tab.barHeight + 40
        readonly property real at: tab.carried >= 0 ? tab.carryY - list.mapToItem(null, 0, 0).y : up
        readonly property real speed: tab.carryY <= 0 ? 0 : at < up ? -8 : at > list.height - 40 ? 8 : 0
        interval: 16
        repeat: true
        running: tab.carried >= 0 && speed !== 0
        onTriggered: {
            const top = list.originY - list.topMargin
            const bottom = Math.max(top, list.originY + list.contentHeight - list.height + list.bottomMargin)
            list.contentY = Math.max(top, Math.min(bottom, list.contentY + speed))
            tab.carryTo(tab.carryY)
        }
    }
    function moveRow(from, to) {
        if (to < 0 || to >= servers.all.length)
            return
        servers.move(servers.all[from], to)
        if (cursor === from)
            cursor = to
        bringInSight(to)
    }

    Connections {
        target: tab.servers

        function onCopiesFound(address, instances) {
            copies.show(address, instances)
        }
    }

    // Moves the keyboard to another row and keeps that row in sight below the bar.
    function moveTo(index) {
        cursor = index
        bringInSight(index)
    }
    function bringInSight(index) {
        list.positionViewAtIndex(index, ListView.Contain)
        const at = list.itemAtIndex(index)
        if (at && at.y < list.contentY + host.inset + barHeight)
            list.contentY = at.y - host.inset - barHeight
    }

    function showMenu(index, anchor) {
        const at = list.itemAtIndex(index)
        serverMenu.target = servers.all[index]
        serverMenu.at = index
        if (anchor)
            serverMenu.popup(anchor, anchor.width - serverMenu.width, anchor.height + 4)
        else if (at)
            serverMenu.popup(at, host.gutter + 58, at.height - 4)
        else
            serverMenu.popup(list, host.gutter + 58, host.inset + barHeight + 20)
    }

    function lab(c) {
        if (c.what === "addServer")
            edit(null)
        else if (c.what === "editServer")
            edit(servers.all[0])
        else if (c.what === "removeServer")
            remove(servers.all[c.index || 0])
        else if (c.what === "moveServer")
            moveRow(c.from, c.to)
        else if (c.what === "serverMenu")
            showMenu(c.index || 0)
        else if (c.what === "carryServer") {
            carriedId = servers.all[c.from].serverId
            gap = c.to
        }
    }

    ListView {
        id: list
        objectName: "serverList"
        anchors.fill: parent
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28
        // A list with other rows is a new model, which would put the view back at its top.
        readonly property var wanted: tab.built ? tab.servers.all : null
        onWantedChanged: {
            const y = contentY
            const kept = count > 0 && wanted !== null
            model = wanted
            if (kept)
                contentY = Math.max(originY - topMargin, Math.min(y, originY + contentHeight - height + bottomMargin))
        }
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Servers")

        // Coming to the list with the keyboard puts it on the first row in sight.
        onActiveFocusChanged: {
            if (!activeFocus || tab.cursor >= 0 || tab.servers.all.length === 0)
                return
            const at = indexAt(tab.host.gutter + 20, contentY + tab.host.inset + tab.barHeight + 20)
            tab.cursor = at >= 0 ? at : 0
        }

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        // The row, or the box under the list, that holds an item.
        function holderOf(item) {
            for (let p = item; p; p = p.parent) {
                if (p.parent === list.contentItem)
                    return p
            }
            return null
        }

        Keys.onPressed: event => {
            const from = list.Window.activeFocusItem
            if (from !== list) {
                // From a row's own buttons the menu key opens that row's menu. Keys from the
                // address box and its Join under the list are theirs.
                const holder = holderOf(from)
                const isMenu = event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))
                if (isMenu && holder && holder !== list.footerItem && holder !== list.headerItem && holder.index !== undefined) {
                    tab.cursor = holder.index
                    tab.showMenu(holder.index)
                    event.accepted = true
                }
                return
            }
            const n = tab.servers.all.length
            if ((event.key === Qt.Key_Up || event.key === Qt.Key_Down) && (event.modifiers & Qt.AltModifier) && tab.cursor >= 0) {
                tab.moveRow(tab.cursor, tab.cursor + (event.key === Qt.Key_Up ? -1 : 1))
                event.accepted = true
                return
            }
            // Past the first or last row the keyboard moves on, out of the list: the last row
            // hands it to the address box under the list, which the controller could not find
            // from inside the list on its own.
            if (event.key === Qt.Key_Down && tab.cursor >= n - 1 && list.footerItem)
                list.footerItem.enter()
            else if (event.key === Qt.Key_Down && tab.cursor < n - 1)
                tab.moveTo(tab.cursor + 1)
            else if (event.key === Qt.Key_Up && tab.cursor > 0)
                tab.moveTo(tab.cursor - 1)
            else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && tab.cursor >= 0) {
                if (!event.isAutoRepeat)
                    tab.servers.join(tab.servers.all[tab.cursor])
            } else if (event.key === Qt.Key_F2 && tab.cursor >= 0)
                tab.edit(tab.servers.all[tab.cursor])
            else if (event.key === Qt.Key_Delete && tab.cursor >= 0) {
                if (!event.isAutoRepeat)
                    tab.remove(tab.servers.all[tab.cursor])
            }
            else if (event.key === Qt.Key_C && (event.modifiers & Qt.ControlModifier) && tab.cursor >= 0)
                tab.servers.copyAddress(tab.servers.all[tab.cursor])
            else if ((event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) && tab.cursor >= 0)
                tab.showMenu(tab.cursor)
            else
                return
            event.accepted = true
        }

        // A list gives its rows no x of their own, so the row sits inside a full width slot.
        delegate: Item {
            id: slot

            required property var modelData
            required property int index

            width: list.width
            height: tab.rowHeight
            opacity: tab.carried === index ? 0.45 : 1

            // Where the row that is being carried would go.
            Rectangle {
                visible: tab.carried >= 0 && (tab.gap === slot.index || (tab.gap === tab.servers.all.length && slot.index === tab.gap - 1))
                x: tab.host.gutter - 10
                y: tab.gap === slot.index ? -1 : parent.height - 1
                z: 2
                width: tab.host.usable + 20
                height: 2
                radius: 1
                color: Theme.accent
            }
            InstanceServerRow {
                x: tab.host.gutter - 10
                width: tab.host.usable + 20
                height: parent.height
                server: slot.modelData
                // Not while the keyboard is down in the address box under the list. With it on the
                // row's own Join, the row's Edit and Remove come up beside it.
                current: (tab.cursor === slot.index && list.Window.activeFocusItem === list) || Pad.within(slot)
                place: tab.pictures[slot.modelData.serverId] ?? null
                scene: tab.scenes[slot.modelData.address] ?? -1
                wide: tab.wide
                friends: tab.friends
                movable: tab.servers.all.length > 1
                carried: tab.carried === slot.index
                onJoinRequested: tab.servers.join(slot.modelData)
                onMenuRequested: anchor => tab.showMenu(slot.index, anchor)
                onPlaceRequested: tab.host.openPlace(place.key)
                onPictureRequested: tab.host.showShots([place.last.shotId], place.last.shotId)
                onCarryStarted: {
                    tab.carriedId = slot.modelData.serverId
                    tab.gap = slot.index
                }
                onCarryMoved: y => tab.carryTo(y)
                onCarryEnded: tab.drop()
            }
        }

        // With nothing saved the list keeps its place and its footer: joining by address
        // is the one thing an empty list is still good for.
        header: Item {
            width: list.width
            height: (tab.servers.privacyTrouble.length > 0 ? trouble.height + 24 : 0) + (tab.servers.all.length === 0 ? 68 : 0)
            visible: height > 0

            SettingsNote {
                id: trouble
                objectName: "privacyTrouble"
                x: tab.host.gutter
                y: 12
                width: tab.host.usable
                visible: tab.servers.privacyTrouble.length > 0
                tone: "warning"
                text: tab.servers.privacyTrouble
                actionText: qsTr("Read it again")
                onTriggered: tab.servers.checkPrivacy()
            }
            EmptyList {
                objectName: "noServers"
                visible: tab.servers.all.length === 0
                x: tab.host.gutter
                y: parent.height - height
                width: tab.host.usable
                height: 68
                stacked: false
                outlined: false
                text: qsTr("No saved servers")
                detail: qsTr("The list is shared with the game's own multiplayer menu.")
            }
        }

        footer: Item {
            width: list.width
            height: direct.height + 44

            function enter() {
                directAddress.forceActiveFocus(Qt.TabFocusReason)
                list.positionViewAtEnd()
            }

            Item {
                id: direct
                objectName: "directConnect"
                x: tab.host.gutter
                y: 36
                width: tab.host.usable
                height: narrow ? 112 : 56

                readonly property bool narrow: width < 720
                readonly property bool valid: directAddress.text.trim().length > 0 && directAddress.text.trim().indexOf(" ") < 0

                function join() {
                    if (!valid)
                        return
                    tab.servers.joinAddress(directAddress.text.trim())
                }

                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Join by address")

                Column {
                    width: direct.narrow ? parent.width : parent.width - 380
                    spacing: 3

                    Label {
                        text: qsTr("Join by address")
                        role: "heading"
                    }
                    Label {
                        width: parent.width
                        text: qsTr("Connect to a server without saving it. The game starts and goes straight in.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Row {
                    x: direct.narrow ? 0 : parent.width - width
                    y: direct.narrow ? 68 : 8
                    spacing: 8

                    TextField {
                        id: directAddress
                        objectName: "directAddress"
                        width: direct.narrow ? Math.min(260, direct.width - 100) : 250
                        iconName: "link"
                        placeholderText: qsTr("play.example.net")
                        invalid: text.length > 0 && !direct.valid
                        onAccepted: direct.join()
                    }
                    Button {
                        objectName: "directJoin"
                        iconName: "play"
                        text: qsTr("Join")
                        enabled: direct.valid
                        onClicked: direct.join()
                    }
                }
            }
        }
    }

    Rectangle {
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: tab.scrollY > 2 ? 1 : 0
        }
        Label {
            x: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            text: tab.servers.all.length === 0 ? qsTr("No servers")
                : InstanceWords.listed([qsTr("%Ln servers", "", tab.servers.all.length),
                  // Once they have answered, asking again now and then is done quietly.
                  tab.known < tab.servers.all.length ? qsTr("pinging") : qsTr("%Ln online", "", tab.servers.all.filter(s => s.status === "online").length)])
            color: Theme.textMuted
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            IconButton {
                objectName: "serverRefresh"
                visible: tab.servers.all.length > 0
                iconName: "refresh-cw"
                tip: qsTr("Ping again")
                enabled: !tab.servers.pinging
                onClicked: tab.servers.refresh()
            }
            Button {
                objectName: "addServer"
                iconName: "plus"
                text: qsTr("Add server")
                onClicked: tab.edit(null)
            }
        }
    }

    Menu {
        id: serverMenu

        property var target: null
        property int at: -1
        readonly property var place: target ? tab.pictures[target.serverId] ?? null : null

        MenuItem {
            text: qsTr("Join")
            iconName: "play"
            onTriggered: tab.servers.join(serverMenu.target)
        }
        MenuItem {
            objectName: "serverMenuCopy"
            text: qsTr("Copy address")
            iconName: "copy"
            onTriggered: tab.servers.copyAddress(serverMenu.target)
        }
        MenuItem {
            visible: serverMenu.place !== null
            text: serverMenu.place ? qsTr("%Ln screenshots from here", "", serverMenu.place.count) : ""
            iconName: "images"
            onTriggered: tab.host.openPlace(serverMenu.place.key)
        }
        MenuItem {
            text: qsTr("Make a desktop shortcut")
            iconName: "monitor"
            onTriggered: App.makeShortcut({ instanceId: tab.inst.instanceId, kind: "server", name: serverMenu.target.name, address: serverMenu.target.address })
        }
        MenuItem {
            text: qsTr("Edit")
            iconName: "pencil"
            onTriggered: tab.edit(serverMenu.target)
        }
        MenuItem {
            visible: tab.servers.all.length > 1
            text: qsTr("Move up")
            iconName: "arrow-up"
            enabled: serverMenu.at > 0
            onTriggered: tab.moveRow(serverMenu.at, serverMenu.at - 1)
        }
        MenuItem {
            visible: tab.servers.all.length > 1
            text: qsTr("Move down")
            iconName: "arrow-down"
            enabled: serverMenu.at < tab.servers.all.length - 1
            onTriggered: tab.moveRow(serverMenu.at, serverMenu.at + 1)
        }
        MenuItem {
            objectName: "serverMenuPrivate"
            text: serverMenu.target && serverMenu.target.keptPrivate ? qsTr("Stop keeping private") : qsTr("Keep private")
            iconName: serverMenu.target && serverMenu.target.keptPrivate ? "eye" : "eye-off"
            onTriggered: tab.servers.keepPrivate(serverMenu.target.address, !serverMenu.target.keptPrivate)
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Remove")
            iconName: "trash-2"
            destructive: true
            onTriggered: tab.remove(serverMenu.target)
        }
    }

    InstanceServerCopies {
        id: copies
        servers: tab.servers
    }

    Dialog {
        id: editor

        property var server: null
        // The player moved the switch. Until then it says what is so for the address, and nothing is taken back.
        property bool privacyChosen: false
        readonly property bool valid: addressField.text.trim().length > 0 && addressField.text.trim().indexOf(" ") < 0

        objectName: "serverDialog"
        title: server ? qsTr("Edit server") : qsTr("Add a server")
        subtitle: server ? "" : qsTr("It shows up in the multiplayer menu in game too.")
        onOpened: {
            nameField.text = server ? server.name : ""
            addressField.text = server ? server.address : ""
            privacyChosen = false
            followPrivacy()
            addressField.forceActiveFocus()
        }

        // The list of private servers is one for all instances, so the address may be on it already. One that gets another
        // address stays private.
        function followPrivacy() {
            if (!privacyChosen)
                privateSwitch.checked = (!!server && server.keptPrivate) || tab.servers.isKeptPrivate(addressField.text.trim())
        }

        function commit() {
            if (!valid)
                return
            const address = addressField.text.trim()
            // First, so nothing else gets to read the list with an address in it that is to stay here.
            if ((privateSwitch.checked || privacyChosen) && privateSwitch.checked !== tab.servers.isKeptPrivate(address) && !tab.servers.keepPrivate(address, privateSwitch.checked)) {
                privateSwitch.checked = tab.servers.isKeptPrivate(address)
                return
            }
            // What was typed stays when it could not be saved.
            if (server ? tab.servers.edit(server, nameField.text.trim(), address) : tab.servers.add(nameField.text.trim(), address))
                close()
        }

        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Address")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: addressField
                objectName: "serverAddress"
                width: parent.width
                iconName: "link"
                placeholderText: qsTr("play.example.net or 192.168.1.20:25565")
                invalid: text.length > 0 && !editor.valid
                onTextChanged: editor.followPrivacy()
                onAccepted: editor.commit()
            }
        }
        Column {
            width: parent.width
            spacing: 6

            Label {
                text: qsTr("Name")
                role: "caption"
                color: Theme.textMuted
            }
            TextField {
                id: nameField
                width: parent.width
                placeholderText: qsTr("Optional. The address is used if you leave this empty.")
                onAccepted: editor.commit()
            }
        }
        Item {
            width: parent.width
            height: Math.max(privateWords.height, privateSwitch.height)

            Column {
                id: privateWords
                width: parent.width - privateSwitch.width - 16
                spacing: 3

                Label {
                    width: parent.width
                    text: qsTr("Keep private")
                    role: "strong"
                }
                Label {
                    id: privateDetail
                    width: parent.width
                    text: qsTr("Its address stays out of your other instances, statistics, exported and shared packs, and copied logs.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.3
                }
            }
            Switch {
                id: privateSwitch
                objectName: "serverPrivateSwitch"
                anchors.right: parent.right
                quiet: true
                onToggled: editor.privacyChosen = true
                Accessible.name: qsTr("Keep private")
                Accessible.description: privateDetail.text
            }
        }

        actions: [
            Button {
                variant: "ghost"
                text: qsTr("Cancel")
                onClicked: editor.close()
            },
            Button {
                objectName: "serverSave"
                variant: "primary"
                text: editor.server ? qsTr("Save") : qsTr("Add server")
                enabled: editor.valid
                onClicked: editor.commit()
            }
        ]
    }
}
