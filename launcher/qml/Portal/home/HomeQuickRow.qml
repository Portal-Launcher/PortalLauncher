import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// A world or a server you can launch straight into. The whole row is the button.
HomeRow {
    id: row

    property var entry: null

    readonly property bool isServer: entry !== null && entry.kind === "server"
    readonly property var instance: entry ? Library.byId(entry.instanceId) : null
    readonly property bool busy: instance !== null && (instance.running || instance.launching)
    readonly property color pingTone: !isServer ? Theme.textDim : entry.ping < 90 ? Theme.positive : entry.ping < 180 ? Theme.warning : Theme.danger
    readonly property real rightEdge: width - 54
    // A server row has an address, ping and player count to fit; the name of the
    // instance it starts only shows when there is room for all of it.
    readonly property bool showInstance: !isServer || width >= 540
    // The game calls every server "Minecraft Server" until someone names it. A row
    // with that name says nothing, so its address is what it goes by.
    readonly property bool unnamed: isServer && (String(entry.name).trim().length === 0 || String(entry.name).trim() === "Minecraft Server")
    readonly property string title: !entry ? "" : unnamed ? String(entry.address).toLowerCase() : entry.name
    readonly property string modeLabel: {
        if (!entry || isServer)
            return ""
        switch (entry.gameMode) {
        case "creative": return qsTr("Creative")
        case "adventure": return qsTr("Adventure")
        case "hardcore": return qsTr("Hardcore")
        case "spectator": return qsTr("Spectator")
        case "survival": return qsTr("Survival")
        // A world file that does not say gets no label rather than a guess.
        default: return ""
        }
    }

    implicitHeight: 56
    inner: stopLoader

    Accessible.role: Accessible.Button
    Accessible.name: !entry ? "" : isServer ? qsTr("Join %1").arg(title) : qsTr("Continue in %1").arg(title)
    Accessible.description: !entry || !instance ? "" : isServer ? qsTr("%1, in %2").arg(entry.address.toLowerCase()).arg(instance.name) : qsTr("%1, in %2").arg(modeLabel).arg(instance.name)

    Loader {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 40
        // A server that did not answer is dimmed, like its row's status says.
        opacity: row.isServer && row.entry.status === "unreachable" ? 0.55 : 1
        sourceComponent: row.isServer ? serverMark : row.entry && String(row.entry.icon).length > 0 ? picture : placeholder

        Component {
            id: serverMark
            HomeServerMark {
                address: row.entry.address
                icon: row.entry.icon
            }
        }
        Component {
            id: picture
            Cover {
                source: row.entry.icon
                radius: Theme.radius
                decodeSize: Qt.size(128, 128)
            }
        }
        Component {
            id: placeholder
            Rectangle {
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: Theme.line

                Icon {
                    anchors.centerIn: parent
                    name: "earth"
                    size: 18
                    color: Theme.textDim
                }
            }
        }
    }

    Label {
        x: 62
        y: 10
        width: Math.max(40, trailing.x - x - 14)
        text: row.title
        role: "strong"
        elide: row.unnamed ? Text.ElideMiddle : Text.ElideRight
    }

    Row {
        id: sub
        x: 62
        y: 32
        spacing: 8

        Label {
            visible: !row.isServer
            text: row.modeLabel
            role: "meta"
            color: row.entry && row.entry.gameMode === "hardcore" ? Theme.danger : Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: row.isServer && !row.unnamed
            width: Math.min(implicitWidth, Math.max(60, (trailing.x - 62) * 0.55))
            text: row.isServer ? row.entry.address.toLowerCase() : ""
            role: "caption"
            font.family: Theme.fontMono
            font.weight: Font.Normal
            color: Theme.textMuted
            elide: Text.ElideMiddle
            anchors.verticalCenter: parent.verticalCenter
        }
        Image {
            visible: row.showInstance
            width: 14
            height: 14
            source: row.instance ? row.instance.icon : ""
            sourceSize: Qt.size(32, 32)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: row.showInstance
            width: Math.max(20, Math.min(implicitWidth, trailing.x - 14 - sub.x - x))
            text: row.instance ? row.instance.name : ""
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // Right side: when a world was last played, or who is on a server and how far away it is.
    Item {
        id: trailing
        x: row.rightEdge - width
        width: row.isServer ? serverStatus.width : played.width
        height: parent.height

        Label {
            id: played
            visible: !row.isServer
            anchors.verticalCenter: parent.verticalCenter
            text: row.entry && !row.isServer ? Format.ago(row.entry.lastPlayed) : ""
            role: "small"
            color: Theme.textMuted
        }

        Row {
            id: serverStatus
            visible: row.isServer
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14

            Row {
                visible: row.isServer && row.entry.status === "online" && row.width >= 380
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter

                Icon {
                    name: "users"
                    size: 13
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: row.isServer ? Number(row.entry.players).toLocaleString(Qt.locale(), "f", 0) : ""
                    role: "small"
                    tabular: true
                    color: row.isServer && row.entry.players > 0 ? Theme.text : Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                visible: row.isServer && row.entry.status === "online"
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter

                // All the bars faintly, the reached ones in color on top.
                Icon {
                    name: "signal"
                    size: 14
                    color: Theme.lineStrong
                    anchors.verticalCenter: parent.verticalCenter

                    Icon {
                        name: !row.isServer || row.entry.ping < 90 ? "signal" : row.entry.ping < 180 ? "signal-medium" : "signal-low"
                        size: 14
                        color: row.pingTone
                    }
                }
                Label {
                    width: 44
                    horizontalAlignment: Text.AlignRight
                    text: row.isServer ? qsTr("%1 ms").arg(row.entry.ping) : ""
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                visible: row.isServer && row.entry.status === "unreachable"
                spacing: 6
                anchors.verticalCenter: parent.verticalCenter

                Icon {
                    name: "wifi-off"
                    size: 14
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Offline")
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                visible: row.isServer && row.entry.status === "pinging"
                spacing: 6
                anchors.verticalCenter: parent.verticalCenter

                // Still: Home can wait on several servers for seconds, and a mark
                // that turns would keep the whole window drawing for all of them.
                Icon {
                    name: "signal"
                    size: 14
                    color: Theme.lineStrong
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Checking")
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    // The play mark shows where a click goes. While the instance is starting
    // or running it becomes the real control, so the game can be stopped here.
    Rectangle {
        visible: (row.hot || row.current) && !row.busy
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        radius: 16
        color: Theme.text

        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 1
            name: "play"
            size: 14
            color: Theme.window
        }
    }
    Loader {
        id: stopLoader
        active: row.busy
        visible: active
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: PlayButton {
            instance: row.instance
            extent: 32
        }
    }

    Rectangle {
        visible: row.instance !== null && row.instance.launching
        x: 10
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 2
        height: 2
        radius: 1
        width: (parent.width - 20) * (row.instance ? row.instance.progress : 0)
        color: Theme.accent
    }
}
