import QtQuick
import Portal
import Portal.Backend
import "InstanceWords.js" as InstanceWords

// One saved server with its live status: message, players, ping.
Item {
    id: row

    property var server: null
    property bool current: false

    signal joinRequested()
    signal editRequested()
    signal removeRequested()
    signal privateRequested(bool on)

    readonly property bool hot: hover.hovered
    readonly property string status: server ? server.status : ""
    readonly property bool keptPrivate: server !== null && server.keptPrivate
    // The game calls every server "Minecraft Server" until someone names it, so one with that name goes by its address.
    readonly property bool unnamed: server !== null && (String(server.name).trim().length === 0 || String(server.name).trim() === "Minecraft Server")
    readonly property int bars: !server || status !== "online" ? 0 : server.ping < 50 ? 5 : server.ping < 100 ? 4 : server.ping < 160 ? 3 : server.ping < 260 ? 2 : 1

    implicitHeight: 68

    Accessible.role: Accessible.ListItem
    Accessible.name: !server ? "" : unnamed ? server.address : server.name
    Accessible.description: keptPrivate ? qsTr("%1. Kept private").arg(statusWords) : statusWords
    readonly property string statusWords: status === "online" ? qsTr("%1 of %2 players, %3 ms").arg(server.players).arg(server.maxPlayers).arg(server.ping)
                                        : status === "pinging" ? qsTr("Pinging") : qsTr("Unreachable")

    HoverHandler {
        id: hover
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radius
        color: row.hot ? Theme.raised : "transparent"
        border.width: row.current ? 1 : 0
        border.color: Theme.accentLine
    }

    Rectangle {
        id: tile
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 44
        radius: 9
        color: row.hot ? Theme.hover : Theme.raised
        opacity: row.status === "unreachable" ? 0.5 : 1

        // A server that ships no icon gets a pattern made from its address.
        Loader {
            anchors.fill: parent
            active: row.server !== null && String(row.server.icon).length === 0
            sourceComponent: PixelGlyph {
                name: row.server ? row.server.address : ""
                cornerRadius: 9
            }
        }
        Loader {
            anchors.fill: parent
            active: row.server !== null && String(row.server.icon).length > 0
            sourceComponent: Cover {
                radius: 9
                source: row.server ? row.server.icon : ""
                pixelated: true
                decodeSize: Qt.size(384, 216)
            }
        }
    }

    Label {
        id: nameLabel
        x: 68
        y: 14
        // The name takes what it needs up to about two thirds of the line, so the address always has room.
        width: Math.min(implicitWidth, Math.max(80, (side.x - x - 16) * 0.64))
        text: !row.server ? "" : row.unnamed ? String(row.server.address).toLowerCase() : row.server.name
        role: "strong"
        color: row.status === "unreachable" ? Theme.textMuted : Theme.text
    }
    Icon {
        id: privateMark
        anchors.left: nameLabel.right
        anchors.leftMargin: 8
        anchors.verticalCenter: nameLabel.verticalCenter
        visible: row.keptPrivate
        name: "eye-off"
        size: 13
        color: Theme.textMuted

        HoverHandler {
            id: overMark
        }
        Tip {
            text: qsTr("Kept private")
            shown: overMark.hovered
        }
    }
    Label {
        anchors.left: row.keptPrivate ? privateMark.right : nameLabel.right
        anchors.leftMargin: 10
        anchors.baseline: nameLabel.baseline
        visible: !row.unnamed
        width: Math.max(0, Math.min(implicitWidth, side.x - x - 12))
        text: row.server ? row.server.address : ""
        role: "meta"
        // Addresses are written in lower case; capitals would make them harder to copy by eye.
        font.capitalization: Font.MixedCase
        elide: Text.ElideMiddle
        color: Theme.textDim
    }

    Label {
        visible: row.status !== "pinging"
        x: 68
        y: 36
        width: side.x - x - 16
        text: row.status === "online" ? row.server.motd : Connection.offline || Connection.troubled ? qsTr("Asked again once you are back online.") : qsTr("No answer. The server may be offline, or the address may be wrong.")
        role: "small"
        color: row.status === "online" ? Theme.textMuted : Theme.textDim
    }
    Skeleton {
        visible: row.status === "pinging"
        x: 68
        y: 40
        width: Math.min(260, side.x - x - 16)
        height: 9
    }

    Row {
        id: side
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12

        Row {
            visible: row.status === "online" && row.width > 620
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Icon {
                name: "users"
                size: 13
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: row.server ? InstanceWords.count(row.server.players) + " / " + InstanceWords.count(row.server.maxPlayers) : ""
                tabular: true
                color: row.server && row.server.players > 0 ? Theme.text : Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        // Ping: five bars, or what is happening instead.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 78
            height: 18

            Row {
                id: barRow
                visible: row.status === "online"
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Repeater {
                    model: 5
                    Item {
                        id: bar
                        required property int index
                        width: 3
                        height: 16
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: 3
                            height: 4 + bar.index * 3
                            radius: 1
                            color: bar.index < row.bars ? (row.bars >= 4 ? Theme.positive : row.bars >= 2 ? Theme.warning : Theme.danger) : Theme.pressed
                        }
                    }
                }
            }
            Label {
                visible: row.status === "online"
                anchors.left: barRow.right
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: row.server ? qsTr("%1 ms").arg(row.server.ping) : ""
                role: "small"
                tabular: true
                color: Theme.textDim
            }
            Row {
                visible: row.status === "pinging"
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Spinner {
                    size: 14
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Pinging")
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                visible: row.status === "unreachable"
                anchors.verticalCenter: parent.verticalCenter
                spacing: 7
                Icon {
                    name: "wifi-off"
                    size: 14
                    color: Theme.danger
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Offline")
                    role: "small"
                    color: Theme.danger
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }

        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 94
            height: 30

            Loader {
                active: row.hot || row.current
                sourceComponent: Row {
                    spacing: 2
                    IconButton {
                        objectName: "serverPrivate"
                        extent: 30
                        iconName: "eye-off"
                        iconSize: 15
                        active: row.keptPrivate
                        quiet: true
                        tip: row.keptPrivate ? qsTr("Stop keeping private") : qsTr("Keep private")
                        onClicked: row.privateRequested(!row.keptPrivate)
                    }
                    IconButton {
                        extent: 30
                        iconName: "pencil"
                        iconSize: 15
                        tip: qsTr("Edit")
                        onClicked: row.editRequested()
                    }
                    IconButton {
                        extent: 30
                        iconName: "trash-2"
                        iconSize: 15
                        tip: qsTr("Remove")
                        onClicked: row.removeRequested()
                    }
                }
            }
        }

        Button {
            objectName: "serverJoin"
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Join")
            iconName: "play"
            variant: row.status === "unreachable" ? "ghost" : "secondary"
            tip: row.status === "unreachable" ? qsTr("Try anyway") : qsTr("Start the game and connect")
            onClicked: row.joinRequested()
        }
    }
}
