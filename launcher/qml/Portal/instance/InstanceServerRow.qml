import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// One saved server with its live status: message, players, ping.
Item {
    id: row

    property var server: null
    property bool current: false
    // The last picture taken there and how many there are ({ last, count }), when that is certain.
    property var place: null
    // Which of Portal's scenes it shows without one.
    property int scene: -1
    // Whether any server in the list has one: then every row has a wide picture, so that the names stay in line.
    property bool wide: false
    // Friends by their name in the game, in lower case.
    property var friends: ({})
    // Whether there is another one to change places with.
    property bool movable: false
    property bool carried: false

    signal joinRequested()
    signal menuRequested(Item anchor)
    signal placeRequested()
    signal pictureRequested()
    signal carryStarted()
    signal carryMoved(real y)
    signal carryEnded()

    readonly property bool hot: hover.hovered || carried
    readonly property var who: server ? server.who : []
    readonly property var known: who.filter(n => friends[n.toLowerCase()] !== undefined)
    readonly property string whoText: {
        if (who.length === 0 || status !== "online")
            return ""
        // Servers name a few of those who are on, not all.
        const more = server.players - who.length
        const names = known.map(n => friends[n.toLowerCase()]).concat(who.filter(n => known.indexOf(n) < 0))
        const list = names.join(", ")
        return more > 0 ? qsTr("On now: %1 and %Ln more", "", more).arg(list) : qsTr("On now: %1").arg(list)
    }
    readonly property int wordsX: wide ? 152 : 68
    readonly property int wordsY: Math.round((height - (whoText.length > 0 ? 58 : 38)) / 2)
    readonly property string status: server ? server.status : ""
    // No answer while this PC has no internet says nothing about the server.
    readonly property bool awayOurselves: Connection.offline || Connection.troubled
    readonly property bool keptPrivate: server !== null && server.keptPrivate
    // The game calls every server "Minecraft Server" until someone names it, so one with that name goes by its address.
    readonly property bool unnamed: server !== null && (String(server.name).trim().length === 0 || String(server.name).trim() === "Minecraft Server")
    readonly property int bars: !server || status !== "online" ? 0 : server.ping < 50 ? 5 : server.ping < 100 ? 4 : server.ping < 160 ? 3 : server.ping < 260 ? 2 : 1

    implicitHeight: wide ? 88 : 68

    Accessible.role: Accessible.ListItem
    Accessible.name: !server ? "" : unnamed ? server.address : server.name
    Accessible.description: keptPrivate ? qsTr("%1. Kept private").arg(statusWords) : statusWords
    readonly property string statusWords: status === "online" ? qsTr("%1 of %2 players, %3 ms").arg(server.players).arg(server.maxPlayers).arg(server.ping)
                                        : status === "pinging" ? qsTr("Pinging") : qsTr("Unreachable")

    HoverHandler {
        id: hover
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: row.menuRequested(more)
    }

    // The handle that carries the row to another place in the list. In the margin, so nothing moves for it.
    Item {
        id: grip
        x: -14
        width: 22
        height: parent.height
        visible: row.movable

        Icon {
            anchors.centerIn: parent
            name: "grip-vertical"
            size: 15
            color: gripHover.hovered || row.carried ? Theme.text : Theme.textDim
            opacity: row.hot || gripHover.hovered ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
        HoverHandler {
            id: gripHover
            cursorShape: row.carried ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
        DragHandler {
            target: null
            dragThreshold: 3
            // The list keeps still meanwhile.
            grabPermissions: PointerHandler.CanTakeOverFromAnything
            xAxis.enabled: false
            onActiveChanged: active ? row.carryStarted() : row.carryEnded()
            onCentroidChanged: if (active) row.carryMoved(grip.mapToItem(null, centroid.position.x, centroid.position.y).y)
        }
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

    Loader {
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        active: row.server !== null
        opacity: row.status === "unreachable" ? 0.5 : 1
        sourceComponent: row.wide ? pictureArt : iconArt
    }

    // The game's own small picture of the server, or a pattern made from its address.
    Component {
        id: iconArt

        Item {
            readonly property bool plain: String(row.server.icon).length === 0
            width: 44
            height: 44

            PixelGlyph {
                anchors.fill: parent
                visible: parent.plain
                name: row.server.address
                cornerRadius: 9
            }
            Cover {
                anchors.fill: parent
                visible: !parent.plain
                radius: 9
                source: row.server.icon
                pixelated: true
                decodeSize: Qt.size(384, 216)
            }
        }
    }

    // The last time here. A click shows the picture, or all of them when there are more.
    Component {
        id: pictureArt

        Item {
            id: picture
            objectName: "serverPicture"
            readonly property bool real: row.place !== null
            width: 124
            height: 70
            scale: pictureTap.pressed ? Theme.pressScaleLarge : 1

            Accessible.role: real ? Accessible.Button : Accessible.Graphic
            Accessible.name: pictureTip.text
            Accessible.onPressAction: look()
            function look() {
                if (real)
                    row.place.count > 1 ? row.placeRequested() : row.pictureRequested()
            }

            InstancePlaceArt {
                anchors.fill: parent
                radius: Theme.radius
                picture: picture.real ? row.place.last.thumbnail : ""
                scene: row.scene
                zoom: pictureHover.hovered ? Theme.artZoom : 1
            }
            HoverHandler {
                id: pictureHover
                enabled: picture.real
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                id: pictureTap
                enabled: picture.real
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: picture.look()
            }
            Tip {
                id: pictureTip
                text: !picture.real ? "" : (row.place.count > 1 ? qsTr("Last screenshot here: %1. %Ln in all", "", row.place.count) : qsTr("Last screenshot here: %1")).arg(Format.agoInside(row.place.last.taken))
                shown: pictureHover.hovered
            }
        }
    }

    // With a picture of the place on the left, the server's own mark goes with its name.
    Loader {
        id: mark
        x: row.wordsX
        anchors.verticalCenter: nameLabel.verticalCenter
        active: row.wide && row.server !== null && String(row.server.icon).length > 0
        width: active ? 20 : 0
        height: 20
        sourceComponent: Cover {
            radius: 4
            source: row.server.icon
            decodeSize: Qt.size(40, 40)
        }
    }
    Label {
        id: nameLabel
        x: row.wordsX + (mark.active ? 28 : 0)
        y: row.wordsY
        // The name takes what it needs up to about two thirds of the line, so the address always has room.
        width: Math.min(implicitWidth, Math.max(80, (side.x - x - 16) * 0.64))
        text: !row.server ? "" : row.unnamed ? String(row.server.address).toLowerCase() : row.server.name
        role: row.wide ? "title" : "strong"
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
        role: "small"
        elide: Text.ElideMiddle
        color: Theme.textMuted
    }

    Label {
        visible: row.status !== "pinging"
        x: row.wordsX
        y: row.wordsY + 22
        width: Math.min(implicitWidth, side.x - x - 16)
        text: row.status === "online" ? row.server.motd : row.awayOurselves ? qsTr("Asked again once you are back online.") : qsTr("No answer")
        role: "small"
        color: Theme.textMuted

        HoverHandler {
            id: silentHover
            enabled: row.status === "unreachable" && !row.awayOurselves
        }
        Tip {
            text: qsTr("The server may be offline, or the address may be wrong.")
            shown: silentHover.hovered
        }
    }
    Skeleton {
        visible: row.status === "pinging"
        x: row.wordsX
        y: row.wordsY + 26
        width: Math.min(260, side.x - x - 16)
        height: 9
    }
    // Who is there is the best reason to join; friends come first.
    Label {
        objectName: "serverWho"
        visible: text.length > 0
        x: row.wordsX
        y: row.wordsY + 42
        width: side.x - x - 16
        text: row.whoText
        role: "small"
        font.weight: row.known.length > 0 ? Font.Medium : Font.Normal
        color: row.known.length > 0 ? Theme.accentText : Theme.text
    }

    Row {
        id: side
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12

        // A column of its own width, so that the numbers of all rows start at the same place.
        Item {
            visible: row.width > 620
            anchors.verticalCenter: parent.verticalCenter
            width: 116
            height: 18

            Row {
                visible: row.status === "online"
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Icon {
                    name: "users"
                    size: 13
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: row.server ? InstanceWords.count(row.server.players) + " / " + InstanceWords.count(row.server.maxPlayers) : ""
                    tabular: true
                    color: row.server && row.server.players > 0 ? Theme.text : Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }

        // Ping: five bars, or what is happening instead. Wider when the words are: they are longer in some languages.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(84, row.status === "pinging" ? askRow.implicitWidth : row.status === "unreachable" ? silentRow.implicitWidth : barRow.width + 8 + pingText.implicitWidth)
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
                id: pingText
                visible: row.status === "online"
                anchors.left: barRow.right
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: row.server ? qsTr("%1 ms").arg(row.server.ping) : ""
                role: "small"
                tabular: true
                color: Theme.textMuted
            }
            Row {
                id: askRow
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
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Row {
                id: silentRow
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

        Button {
            objectName: "serverJoin"
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Join")
            iconName: "play"
            variant: row.status === "unreachable" ? "ghost" : "secondary"
            tip: row.status === "unreachable" ? qsTr("Try anyway") : qsTr("Start the game and connect")
            onClicked: row.joinRequested()
        }
        IconButton {
            id: more
            objectName: "serverMore"
            anchors.verticalCenter: parent.verticalCenter
            extent: 30
            iconName: "ellipsis"
            tip: qsTr("More")
            onClicked: row.menuRequested(more)
        }
    }
}
