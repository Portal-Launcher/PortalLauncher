import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../friends/WorldWords.js" as WorldWords

// A world or a server you can launch straight into. The whole row is the button.
HomeRow {
    id: row

    property var entry: null

    // A world friends keep going together, as SharedWorlds tells it: { ... }, or null.
    readonly property var shared: entry !== null && entry.shared ? entry.shared : null
    // The one thing to do with it next, and whether a click does it. Anything else is looked at first.
    readonly property var next: shared ? WorldWords.action(shared, Date.now()) : null
    readonly property bool goes: shared === null || next !== null && (next.key === "play" || next.key === "join")
    readonly property bool joins: shared !== null && next !== null && next.key === "join"
    // Who is in it, or who was.
    readonly property string sharedLine: !shared ? "" : shared.state === "played" && shared.who ? qsTr("%1 is playing").arg(shared.who)
        : shared.state === "free" && shared.lastAt > 0 ? (shared.lastMine ? Format.ago(shared.lastAt) : qsTr("%1 played %2", "a friend and when: Sam played yesterday").arg(shared.lastBy).arg(Format.agoInside(shared.lastAt)))
        : WorldWords.state(shared)
    readonly property bool isServer: entry !== null && entry.kind === "server"
    readonly property var instance: entry ? Library.byId(entry.instanceId) : null
    readonly property bool busy: instance !== null && (instance.running || instance.launching)
    // The game calls every server "Minecraft Server" until someone names it. A row
    // with that name says nothing, so its address is what it goes by.
    readonly property bool unnamed: isServer && (String(entry.name).trim().length === 0 || String(entry.name).trim() === "Minecraft Server")
    readonly property string title: !entry ? "" : unnamed ? String(entry.address).toLowerCase() : entry.name
    readonly property string modeLabel: {
        if (!entry || isServer || shared)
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

    readonly property bool online: isServer && entry.status === "online"
    // The play mark or the control takes the place of what stands at the end of the row.
    readonly property bool marked: hot || current || busy

    implicitHeight: 46
    inner: stopLoader

    Accessible.role: Accessible.Button
    Accessible.name: !entry ? "" : isServer || joins ? qsTr("Join %1").arg(title) : qsTr("Continue in %1").arg(title)
    Accessible.description: !entry || !instance ? "" : shared ? qsTr("%1, %2").arg(instance.name).arg(sharedLine) : isServer ? qsTr("%1, in %2").arg(String(entry.address || "").toLowerCase()).arg(instance.name) : modeLabel.length > 0 ? qsTr("%1, in %2").arg(modeLabel).arg(instance.name) : instance.name

    Loader {
        active: !row.plain
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 32
        height: 32
        // A server that did not answer is dimmed, like its row's status says.
        opacity: row.isServer && row.entry.status === "unreachable" ? 0.55 : 1
        sourceComponent: row.isServer ? serverMark : row.entry && String(row.entry.icon).length > 0 ? picture : placeholder

        Component {
            id: serverMark
            HomeServerMark {
                address: row.entry.address
                icon: row.entry.icon
                radius: Theme.radiusSm
            }
        }
        Component {
            id: picture
            Cover {
                source: row.entry.icon
                radius: Theme.radiusSm
                decodeSize: Qt.size(96, 96)
            }
        }
        Component {
            id: placeholder
            Rectangle {
                radius: Theme.radiusSm
                color: Theme.raised
                border.width: 1
                border.color: Theme.line

                Icon {
                    anchors.centerIn: parent
                    name: "earth"
                    size: 16
                    color: Theme.textDim
                }
            }
        }
    }

    Column {
        visible: !row.plain
        x: 52
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(40, trailing.x - x - 12)
        spacing: 2

        Label {
            width: parent.width
            text: row.title
            role: "strong"
            elide: row.unnamed ? Text.ElideMiddle : Text.ElideRight
        }
        Row {
            width: parent.width
            spacing: 6

            Label {
                id: hard
                visible: row.entry !== null && row.entry.gameMode === "hardcore"
                text: row.modeLabel
                role: "small"
                color: Theme.danger
            }
            // The pack it starts; two worlds can have the same name.
            Label {
                width: Math.min(implicitWidth, parent.width - (hard.visible ? hard.width + 6 : 0))
                text: row.shared ? row.sharedLine : row.instance ? row.instance.name : ""
                role: "small"
                color: Theme.textMuted
            }
        }
    }

    // When a world was last played, or who is on a server.
    Row {
        id: trailing
        visible: !row.plain
        x: row.width - 10 - Math.max(row.marked ? 32 : 0, width)
        anchors.verticalCenter: parent.verticalCenter
        opacity: row.marked ? 0 : 1
        spacing: 5

        Icon {
            visible: row.isServer
            name: !row.isServer ? "" : row.online ? "users" : row.entry.status === "pinging" ? "signal" : "wifi-off"
            size: 13
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: !row.entry || row.shared ? "" : !row.isServer ? Format.ago(row.entry.lastPlayed)
                : row.online ? Number(row.entry.players).toLocaleString(Qt.locale(), "f", 0)
                : row.entry.status === "pinging" ? qsTr("Checking") : qsTr("Offline")
            role: "small"
            tabular: true
            color: row.online && row.entry.players > 0 ? Theme.text : Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // The play mark shows where a click goes. While the instance is starting
    // or running it becomes the real control, so the game can be stopped here.
    Rectangle {
        z: 1
        // On a picture it is always there, quiet until it is pointed at: a click on the picture starts the game.
        readonly property bool lit: row.hot || row.current
        visible: (lit || row.plain) && !row.busy && row.goes
        anchors.right: parent.right
        anchors.rightMargin: row.plain ? 12 : 10
        y: row.plain ? parent.height - height - 12 : Math.round((parent.height - height) / 2)
        width: 32
        height: 32
        radius: 16
        color: lit ? (row.down ? Theme.buttonPressed : Theme.button) : Theme.artPlate

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: row.joins ? 0 : 1
            name: row.joins ? "door-open" : "play"
            size: 14
            color: parent.lit ? Theme.buttonInk : Theme.onArt
        }
    }
    Loader {
        id: stopLoader
        z: 1
        active: row.busy
        visible: active
        anchors.right: parent.right
        anchors.rightMargin: row.plain ? 12 : 10
        y: row.plain ? parent.height - height - 12 : Math.round((parent.height - height) / 2)
        sourceComponent: PlayButton {
            instance: row.instance
            extent: 32
            onArt: row.plain
        }
    }

    Rectangle {
        z: 1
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
