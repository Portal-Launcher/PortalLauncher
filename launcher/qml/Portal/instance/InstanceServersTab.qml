import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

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

    function askRemove(server) {
        host.confirm(qsTr("Remove \"%1\"?").arg(server.name), qsTr("It is taken off the server list of this instance. The server itself is not touched."), qsTr("Remove server"),
                     () => tab.servers.remove(server))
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
        list.positionViewAtIndex(index, ListView.Contain)
        const at = list.itemAtIndex(index)
        if (at && at.y < list.contentY + host.inset + barHeight)
            list.contentY = at.y - host.inset - barHeight
    }

    // The row's Edit and Remove show only under the pointer; the keyboard and a controller
    // have them here, beside the row.
    function showMenu(index) {
        const at = list.itemAtIndex(index)
        serverMenu.target = servers.all[index]
        if (at)
            serverMenu.popup(at, host.gutter + 58, at.height - 4)
        else
            serverMenu.popup(list, host.gutter + 58, host.inset + barHeight + 20)
    }

    function lab(c) {
        if (c.what === "addServer")
            edit(null)
        else if (c.what === "editServer")
            edit(servers.all[0])
    }

    ListView {
        id: list
        objectName: "serverList"
        anchors.fill: parent
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28
        model: tab.built ? tab.servers.all : null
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
            else if (event.key === Qt.Key_Delete && tab.cursor >= 0)
                tab.askRemove(tab.servers.all[tab.cursor])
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
            height: 68

            InstanceServerRow {
                x: tab.host.gutter - 10
                width: tab.host.usable + 20
                height: parent.height
                server: slot.modelData
                // Not while the keyboard is down in the address box under the list. With it on the
                // row's own Join, the row's Edit and Remove come up beside it.
                current: (tab.cursor === slot.index && list.Window.activeFocusItem === list) || Pad.within(slot)
                onJoinRequested: tab.servers.join(slot.modelData)
                onEditRequested: tab.edit(slot.modelData)
                onRemoveRequested: tab.askRemove(slot.modelData)
                onPrivateRequested: on => tab.servers.keepPrivate(slot.modelData.address, on)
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
                text: qsTr("No saved servers")
                detail: qsTr("The list is shared with the game's own multiplayer menu.")
            }
        }

        footer: Item {
            width: list.width
            height: direct.height + 28

            function enter() {
                directAddress.forceActiveFocus(Qt.TabFocusReason)
                list.positionViewAtEnd()
            }

            Panel {
                id: direct
                objectName: "directConnect"
                x: tab.host.gutter
                y: 20
                width: tab.host.usable
                height: narrow ? 128 : 82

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
                    x: 18
                    y: 16
                    width: direct.narrow ? parent.width - 36 : parent.width - 36 - 360
                    spacing: 3

                    Label {
                        text: qsTr("Join by address")
                        role: "title"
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
                    x: direct.narrow ? 18 : parent.width - width - 18
                    y: direct.narrow ? 78 : 24
                    spacing: 8

                    TextField {
                        id: directAddress
                        objectName: "directAddress"
                        width: direct.narrow ? Math.min(260, direct.width - 36 - 100) : 250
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
                : Format.count(tab.servers.all.length, qsTr("1 server"), qsTr("%1 servers")) + "  /  "
                  + (tab.servers.pinging ? qsTr("pinging") : qsTr("%1 online").arg(tab.servers.all.filter(s => s.status === "online").length))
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

        MenuItem {
            text: qsTr("Join")
            iconName: "play"
            onTriggered: tab.servers.join(serverMenu.target)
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
            onTriggered: tab.askRemove(serverMenu.target)
        }
    }

    InstanceServerCopies {
        id: copies
        servers: tab.servers
    }

    Dialog {
        id: editor

        property var server: null
        readonly property bool valid: addressField.text.trim().length > 0 && addressField.text.trim().indexOf(" ") < 0

        objectName: "serverDialog"
        title: server ? qsTr("Edit server") : qsTr("Add a server")
        subtitle: server ? "" : qsTr("It shows up in the multiplayer menu in game too.")
        onOpened: {
            nameField.text = server ? server.name : ""
            addressField.text = server ? server.address : ""
            privateSwitch.checked = server ? server.keptPrivate : false
            addressField.forceActiveFocus()
        }

        function commit() {
            if (!valid)
                return
            const address = addressField.text.trim()
            // First, so nothing else gets to read the list with an address in it that is to stay here.
            if (privateSwitch.checked !== tab.servers.isKeptPrivate(address) && !tab.servers.keepPrivate(address, privateSwitch.checked)) {
                privateSwitch.checked = tab.servers.isKeptPrivate(address)
                return
            }
            if (server)
                tab.servers.edit(server, nameField.text.trim(), addressField.text.trim())
            else
                tab.servers.add(nameField.text.trim(), addressField.text.trim())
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
