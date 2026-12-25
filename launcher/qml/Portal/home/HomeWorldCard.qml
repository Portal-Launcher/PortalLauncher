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
        source: card.taken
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
            GradientStop { position: Math.max(0.02, 1 - 52 / Math.max(1, card.height)); color: Theme.alpha(Theme.obsidian, 0.76) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.92) }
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
        width: parent.width - 28 - (card.marked ? 44 : 0)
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
            spacing: 6

            Label {
                id: hard
                visible: card.entry !== null && card.entry.gameMode === "hardcore"
                text: card.modeLabel
                role: "small"
                color: Theme.onArt
            }
            // The pack it starts, and when it was played or who is there.
            Label {
                width: Math.min(implicitWidth, parent.width - (hard.visible ? hard.width + 6 : 0))
                text: {
                    if (!card.entry || !card.instance)
                        return ""
                    const e = card.entry
                    const more = card.shared ? card.sharedLine : !card.isServer ? Format.agoInside(e.lastPlayed) : card.online ? qsTr("%Ln online", "", e.players)
                               : e.status === "pinging" ? "" : qsTr("offline")
                    // Who is in it matters more than the pack, so it is not what gets cut.
                    if (card.shared)
                        return qsTr("%1, %2").arg(more).arg(card.instance.name)
                    return more.length > 0 ? qsTr("%1, %2").arg(card.instance.name).arg(more) : card.instance.name
                }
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
