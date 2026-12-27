import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// A world or a server as a picture, large enough to know it again. One click goes straight in. The picture is one the
// player took there; until there is one, the pack's.
HomeQuickRow {
    id: card

    // The pack that leads the page has its screenshots read already.
    property InstanceDetail known: null
    readonly property InstanceDetail own: InstanceDetail {
        view: "newestShot"
        instance: card.known === null ? card.instance : null
    }
    readonly property var shots: (known || own).screenshots
    readonly property url taken: {
        if (!entry || instance === null || shots.loading || shared && shared.folder.length === 0)
            return ""
        if (!isServer && String(shots.worldPictures[entry.folder] || "").length > 0)
            return shots.worldPictures[entry.folder]
        const key = isServer ? shots.serverKey(entry.address) : shots.worldKey(entry.folder)
        const there = shots.all.filter(s => s.placeKey === key)
        const best = there.find(s => shots.favorites[s.shotId] === true) || there[0]
        return best ? best.thumbnail : ""
    }

    plain: true

    // The picture above this one is of the same pack. Without one from the game this world then has a view of its own,
    // so that two worlds do not look like one.
    property bool twin: false
    readonly property string ownView: {
        if (!twin || !entry || instance === null || shots.loading || String(taken).length > 0)
            return ""
        const scene = Scenes.suited(entry.entryId, entry.name)
        return Scenes.picture(pack.scene === scene ? (scene + 5) % Scenes.count : scene)
    }

    InstanceArt {
        id: pack
        anchors.fill: parent
        instance: card.instance
        zoom: view.zoom
        decodeSize: Qt.size(768, 432)
        opacity: card.isServer && card.entry.status === "unreachable" ? 0.6 : 1
    }
    // Held a little above the middle: the foot of a picture from the game is the player's own hand and bars.
    HomeArt {
        id: view
        anchors.fill: parent
        visible: ready
        source: String(card.taken).length > 0 ? card.taken : card.ownView
        scrim: 0
        side: 0
        focusY: 0.38
        decodeSize: Qt.size(768, 432)
        zoom: card.hot || card.current ? Theme.artZoom : 1

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    // Dark along the foot, where the words are.
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        gradient: Gradient {
            GradientStop { position: Math.max(0, 1 - 104 / Math.max(1, card.height)); color: Theme.alpha(Theme.obsidian, 0) }
            GradientStop { position: Math.max(0.02, 1 - 56 / Math.max(1, card.height)); color: Theme.alpha(Theme.obsidian, 0.88) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.96) }
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: card.hot || card.current ? Theme.onArtLineStrong : Theme.onArtRim
    }

    Column {
        x: 14
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 11
        width: parent.width - 28 - 40
        spacing: 2

        Label {
            width: parent.width
            text: card.title
            role: "strong"
            color: Theme.onArt
            elide: card.unnamed ? Text.ElideMiddle : Text.ElideRight
        }
        Row {
            width: parent.width
            spacing: 12

            Label {
                id: hard
                visible: card.entry !== null && card.entry.gameMode === "hardcore"
                text: card.modeLabel
                role: "small"
                color: Theme.onArt
            }
            // The pack it starts, and when it was played or who is there.
            Label {
                width: Math.min(implicitWidth, parent.width - (hard.visible ? hard.width + 12 : 0) - (more.visible ? more.width + 12 : 0))
                // Who is in a shared one matters, and there is no room for the pack beside that.
                visible: more.text.length === 0 || !card.shared
                text: card.instance ? card.instance.name : ""
                role: "small"
                color: Theme.onArtMuted
            }
            // A long name gives way to this and not the other way round.
            Label {
                id: more
                visible: text.length > 0
                width: Math.min(implicitWidth, card.shared ? parent.width - (hard.visible ? hard.width + 12 : 0) : parent.width * 0.6)
                text: !card.entry || !card.instance ? "" : card.shared ? card.sharedLine : !card.isServer ? Format.ago(card.entry.lastPlayed)
                    : card.online ? qsTr("%Ln online", "", card.entry.players) : card.entry.status === "pinging" ? "" : qsTr("offline")
                role: "small"
                color: Theme.onArtMuted
            }
        }
    }
    FocusRing {
        visible: card.current
        ringRadius: Theme.radiusLg
    }
}
