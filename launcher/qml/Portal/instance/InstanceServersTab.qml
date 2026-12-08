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
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    property int cursor: -1

    // The servers are only asked while this tab exists and the page is on screen.
    readonly property bool asking: host.active
    onAskingChanged: servers.active = asking
    Component.onCompleted: servers.active = asking
    Component.onDestruction: servers.active = false

    function edit(server) {
        editor.server = server
        editor.open()
    }

    function askRemove(server) {
        host.confirm(qsTr("Remove \"%1\"?").arg(server.name), qsTr("It is taken off the server list of this instance. The server itself is not touched."), qsTr("Remove server"),
                     () => tab.servers.remove(server))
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
        model: tab.servers.all
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Servers")

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            const n = tab.servers.all.length
            if (event.key === Qt.Key_Down)
                tab.cursor = Math.min(n - 1, tab.cursor + 1)
            else if (event.key === Qt.Key_Up)
                tab.cursor = Math.max(0, tab.cursor - 1)
            else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && tab.cursor >= 0)
                tab.servers.join(tab.servers.all[tab.cursor])
            else if (event.key === Qt.Key_F2 && tab.cursor >= 0)
                tab.edit(tab.servers.all[tab.cursor])
            else if (event.key === Qt.Key_Delete && tab.cursor >= 0)
                tab.askRemove(tab.servers.all[tab.cursor])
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
                current: tab.cursor === slot.index && list.activeFocus
                onJoinRequested: tab.servers.join(slot.modelData)
                onEditRequested: tab.edit(slot.modelData)
                onRemoveRequested: tab.askRemove(slot.modelData)
            }
        }

        // With nothing saved the list keeps its place and its footer: joining by address
        // is the one thing an empty list is still good for.
        header: Item {
            width: list.width
            height: tab.servers.all.length === 0 ? 68 : 0
            visible: height > 0

            EmptyList {
                objectName: "noServers"
                x: tab.host.gutter
                width: tab.host.usable
                height: parent.height
                stacked: false
                text: qsTr("No saved servers")
                detail: qsTr("The list is shared with the game's own multiplayer menu.")
            }
        }

        footer: Item {
            width: list.width
            height: direct.height + 28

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
            addressField.forceActiveFocus()
        }

        function commit() {
            if (!valid)
                return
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
