import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Jump back in: the instance you played last, as wide art with the way back
// into the game on top of it.
FocusScope {
    id: hero

    property var instance: null
    // Quick play entries of this instance, newest first.
    property var targets: []
    // What Play has to do first, or null when the instance is ready.
    property var pending: null
    // Friends who are playing this instance right now.
    property var friends: []

    signal opened()
    signal menuRequested(Item anchor, real x, real y)
    signal quickPlay(var entry)

    readonly property bool busy: instance !== null && (instance.running || instance.launching)
    readonly property int pad: width < 760 ? 20 : 28
    readonly property string name: instance ? instance.name : ""
    readonly property real titleWidth: Math.max(220, Math.min(width - pad * 2, width * 0.74))
    readonly property bool tight: width < 720 || fullSize.advanceWidth > titleWidth

    // The newest target first, then the newest of the other kind, so a world
    // and a server are both one click away when the instance has both.
    readonly property var firstTarget: targets.length > 0 ? targets[0] : null
    readonly property var secondTarget: {
        if (targets.length < 2)
            return null
        for (let i = 1; i < targets.length; i++) {
            if (targets[i].kind !== targets[0].kind)
                return targets[i]
        }
        return targets[1]
    }

    function megabytes(bytes) {
        const mb = bytes / 1e6
        return mb >= 1000 ? qsTr("%1 GB").arg((mb / 1000).toLocaleString(Qt.locale(), "f", 1)) : qsTr("%1 MB").arg(Math.max(1, Math.round(mb)))
    }

    readonly property string pendingText: {
        if (!pending || busy)
            return ""
        if (pending.kind === "sync") {
            const n = (pending.added || 0) + (pending.updated || 0) + (pending.removed || 0)
            return qsTr("%1 changed %2 since you played. Play brings them in first, about %3.")
                .arg(pending.by).arg(Format.count(n, qsTr("1 mod"), qsTr("%1 mods"))).arg(megabytes(pending.bytes))
        }
        return qsTr("Play downloads %1 first.").arg(megabytes(pending.bytes))
    }
    readonly property string friendsText: {
        if (friends.length === 0)
            return ""
        if (friends.length === 1)
            return qsTr("%1 is playing this now").arg(friends[0].name)
        if (friends.length === 2)
            return qsTr("%1 and %2 are playing this now").arg(friends[0].name).arg(friends[1].name)
        return qsTr("%1 and %2 others are playing this now").arg(friends[0].name).arg(friends.length - 1)
    }

    function chipText(entry) {
        if (!entry)
            return ""
        return entry.kind === "server" ? qsTr("Join %1").arg(entry.name) : qsTr("Continue in %1").arg(entry.name)
    }

    function chipDetail(entry) {
        if (!entry || entry.kind !== "server")
            return ""
        if (entry.status === "online")
            return Format.count(entry.players, qsTr("1 online"), qsTr("%1 online"))
        return entry.status === "pinging" ? "" : qsTr("Offline")
    }

    implicitHeight: 360

    // A different instance fades in instead of popping.
    onInstanceChanged: appear.restart()

    NumberAnimation {
        id: appear
        target: hero
        property: "opacity"
        from: 0.25
        to: 1
        duration: Theme.slow
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Jump back in: %1").arg(name)

    TextMetrics {
        id: fullSize
        font.family: Theme.fontDisplay
        font.pixelSize: 56
        font.letterSpacing: 0.4
        text: hero.name.toUpperCase()
    }

    HoverHandler {
        id: pointer
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: eventPoint => hero.menuRequested(hero, eventPoint.position.x, eventPoint.position.y)
    }

    HomeArt {
        id: art
        anchors.fill: parent
        source: hero.instance ? hero.instance.cover : ""
        focusY: 0.62

        // The art leans away from the cursor by a few pixels. Still when motion is reduced.
        readonly property bool follows: pointer.hovered && !Theme.reduceMotion
        panX: follows ? (pointer.point.position.x / Math.max(1, hero.width) - 0.5) * 2 : 0
        panY: follows ? (pointer.point.position.y / Math.max(1, hero.height) - 0.5) * 2 : 0

        Behavior on panX {
            enabled: !Theme.reduceMotion
            SmoothedAnimation { velocity: -1; duration: 520 }
        }
        Behavior on panY {
            enabled: !Theme.reduceMotion
            SmoothedAnimation { velocity: -1; duration: 520 }
        }
    }

    // Without a cover the instance icon stands in, large and off to the right.
    Image {
        visible: !art.ready
        anchors.right: parent.right
        anchors.rightMargin: Math.round(parent.width * 0.09)
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(160, parent.height * 0.46)
        height: width
        source: hero.instance ? hero.instance.icon : ""
        sourceSize: Qt.size(256, 256)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        opacity: 0.85
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.08)
    }

    Row {
        x: hero.pad
        y: hero.pad
        spacing: 6

        StatusPill {
            visible: hero.instance !== null && hero.instance.running
            text: qsTr("Playing")
            tone: Theme.positive
            pulsing: true
        }
        StatusPill {
            visible: hero.instance !== null && !hero.instance.running
            text: !hero.instance ? "" : hero.instance.lastPlayed > 0 ? qsTr("Played %1").arg(Format.ago(hero.instance.lastPlayed)) : qsTr("Not played yet")
            tone: "#ffffff"
            iconName: "history"
        }
        StatusPill {
            visible: hero.instance !== null && hero.instance.updateCount > 0 && !hero.busy
            text: hero.instance ? Format.count(hero.instance.updateCount, qsTr("1 update"), qsTr("%1 updates")) : ""
            tone: "#ffffff"
            iconName: "arrow-up"
        }
        StatusPill {
            visible: hero.instance !== null && hero.instance.shareRole !== "" && hero.width >= 620
            text: hero.instance && hero.instance.shareRole === "owner" ? qsTr("Shared by you") : qsTr("Shared with you")
            tone: "#ffffff"
            iconName: "users"
        }
    }

    Column {
        id: block
        x: hero.pad
        anchors.bottom: parent.bottom
        anchors.bottomMargin: hero.pad
        width: parent.width - hero.pad * 2
        spacing: 0

        Label {
            width: hero.titleWidth
            text: hero.name
            role: "hero"
            font.pixelSize: hero.tight ? 40 : 56
            lineHeight: 0.9
            color: "#ffffff"
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }

        Item { width: 1; height: hero.tight ? 8 : 4 }

        Label {
            width: parent.width
            text: {
                const inst = hero.instance
                if (!inst)
                    return ""
                const parts = [inst.mcVersion, inst.loader]
                if (inst.modCount > 0)
                    parts.push(Format.count(inst.modCount, qsTr("1 mod"), qsTr("%1 mods")))
                if (inst.playtime >= 60)
                    parts.push(qsTr("%1 played").arg(Format.playtime(inst.playtime)))
                return parts.join("  /  ")
            }
            role: "meta"
            color: Qt.rgba(1, 1, 1, 0.9)
        }

        // One quiet line for what is different since last time. Hidden when nothing is.
        Item {
            width: parent.width
            height: visible ? 34 : 0
            visible: hero.friendsText.length > 0 || hero.pendingText.length > 0

            Row {
                anchors.bottom: parent.bottom
                spacing: 16

                Row {
                    visible: hero.friendsText.length > 0
                    spacing: 8

                    Row {
                        spacing: -6
                        anchors.verticalCenter: parent.verticalCenter

                        Repeater {
                            model: hero.friends.slice(0, 3)

                            Avatar {
                                required property var modelData
                                size: 20
                                name: modelData.name
                                image: modelData.avatar || ""
                            }
                        }
                    }
                    Label {
                        text: hero.friendsText
                        role: "small"
                        font.weight: Font.Medium
                        color: "#ffffff"
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Row {
                    visible: hero.pendingText.length > 0 && (hero.friendsText.length === 0 || hero.width >= 900)
                    spacing: 7

                    Icon {
                        name: hero.pending && hero.pending.kind === "sync" ? "refresh-cw" : "download"
                        size: 14
                        color: Qt.rgba(1, 1, 1, 0.82)
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        width: Math.min(implicitWidth, block.width - 30)
                        text: hero.pendingText
                        role: "small"
                        color: Qt.rgba(1, 1, 1, 0.82)
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }

        Item { width: 1; height: 18 }

        Item {
            width: parent.width
            height: 48

            Row {
                id: mainActions
                spacing: 10

                HomePlayButton {
                    id: playButton
                    objectName: "homePlay"
                    instance: hero.instance
                    focus: true
                    width: hero.width < 620 ? 168 : 208
                }
                HomeArtButton {
                    objectName: "homeOpen"
                    text: qsTr("Open")
                    iconName: "panel-right-open"
                    tip: qsTr("Mods, worlds, logs and settings")
                    onClicked: hero.opened()
                }
            }

            Row {
                id: chips
                readonly property real room: parent.width - mainActions.width - 18
                anchors.left: mainActions.right
                anchors.leftMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8

                HomeArtButton {
                    id: firstChip
                    objectName: "homeChip1"
                    visible: hero.firstTarget !== null && chips.room >= 150
                    width: Math.min(implicitWidth, Math.min(340, chips.room))
                    pill: true
                    enabled: !hero.busy
                    iconName: hero.firstTarget && hero.firstTarget.kind === "server" ? "server" : "earth"
                    text: hero.chipText(hero.firstTarget)
                    detail: hero.chipDetail(hero.firstTarget)
                    live: hero.firstTarget !== null && hero.firstTarget.status === "online"
                    onClicked: hero.quickPlay(hero.firstTarget)
                }
                HomeArtButton {
                    objectName: "homeChip2"
                    visible: hero.secondTarget !== null && firstChip.visible && firstChip.width + 8 + Math.min(implicitWidth, 200) <= chips.room
                    width: Math.min(implicitWidth, Math.min(340, chips.room - firstChip.width - 8))
                    pill: true
                    enabled: !hero.busy
                    iconName: hero.secondTarget && hero.secondTarget.kind === "server" ? "server" : "earth"
                    text: hero.chipText(hero.secondTarget)
                    detail: hero.chipDetail(hero.secondTarget)
                    live: hero.secondTarget !== null && hero.secondTarget.status === "online"
                    onClicked: hero.quickPlay(hero.secondTarget)
                }
            }
        }
    }

    IconButton {
        id: more
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: hero.pad - 6
        iconName: "ellipsis"
        iconColor: "#ffffff"
        onImage: true
        tip: qsTr("More")
        onClicked: hero.menuRequested(more, 0, more.height + 6)
    }
}
