import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "Shade.js" as Shade
import "../stats/StatsWords.js" as Words

// Jump back in: the instance you played last, as wide art with the way back
// into the game on top of it. Play is the one big action; one shortcut into a
// world or server sits beside it, and the name opens the instance.
FocusScope {
    id: hero

    property var instance: null
    // Quick play entries of this instance, newest first.
    property var targets: []
    // What Play has to do first, or null when the instance is ready.
    property var pending: null
    // The newest picture taken in the world or on the server the button beside Play goes to, "" without one.
    property url glimpse
    // A picture from the game to show in place of the pack's own, "" to show that one.
    property url poster
    // Friends who are playing this instance right now.
    property var friends: []

    signal opened()
    signal menuRequested(Item anchor, real x, real y)
    signal quickPlay(var entry)

    readonly property LaunchState launch: LaunchState {
        instance: hero.instance
    }
    readonly property bool busy: launch.busy
    readonly property int pad: width < 760 ? 22 : 32
    readonly property string name: instance ? instance.name : ""
    readonly property real titleWidth: Math.max(220, Math.min(width - pad * 2, Math.max(460, width * 0.56)))
    readonly property bool tight: width < 720 || fullSize.advanceWidth > titleWidth

    // The shortcut beside Play: the newest world or server of this instance. A
    // server that did not answer is passed over while there is anything else.
    readonly property var chipTarget: {
        for (let i = 0; i < targets.length; i++) {
            if (!(targets[i].kind === "server" && targets[i].status === "unreachable"))
                return targets[i]
        }
        return targets.length > 0 ? targets[0] : null
    }

    // Which one the button beside Play goes to, and nothing when the hero is too narrow for it.
    readonly property string offered: chipTarget !== null && chip.room >= 150 ? chipTarget.entryId : ""

    function megabytes(bytes) {
        const mb = bytes / 1e6
        return mb >= 1000 ? qsTr("%1 GB").arg((mb / 1000).toLocaleString(Qt.locale(), "f", 1)) : qsTr("%1 MB").arg(Math.max(1, Math.round(mb)))
    }

    readonly property string pendingText: {
        if (!pending || busy)
            return ""
        if (pending.kind === "sync") {
            const n = (pending.added || 0) + (pending.updated || 0) + (pending.removed || 0)
            return qsTr("%1 changed %2 since you played. Play downloads them first, about %3.")
                .arg(pending.by).arg(qsTr("%Ln mods", "", n)).arg(megabytes(pending.bytes))
        }
        return qsTr("Play downloads about %1 first.").arg(megabytes(pending.bytes))
    }
    // What the last visit was: { start, end, seconds, world }, empty when Portal did not see it.
    property var visit: ({})
    // Pictures taken in that visit which nobody has looked at yet.
    property int newShots: 0
    signal shotsRequested()
    // Where the way back into a world leads, as a small picture; empty shows its icon.
    property url chipView
    // The dark behind the words, in the picture's own colour.
    property color shade: {
        // Asked again once the picture shows, and once it has been read.
        const there = art.ready || !art.ready
        return Shade.of(there && Feed.picturesRead >= 0 ? Feed.colorOf(glimpsed.shown ? glimpsed.held : art.source) : Theme.obsidian, Theme.obsidian)
    }
    Behavior on shade {
        ColorAnimation { duration: Theme.slow }
    }
    readonly property string why: {
        if (!instance)
            return ""
        if (instance.running)
            return instance.asideState === "aside" ? qsTr("Set aside") : qsTr("Playing now")
        if (!(instance.lastPlayed > 0))
            return qsTr("Not played yet")
        if (!(visit.seconds >= 60))
            return qsTr("Played %1").arg(Format.agoInside(instance.lastPlayed))
        const when = Format.ago(visit.end)
        const took = Words.span(visit.seconds)
        return visit.world.length > 0 ? qsTr("%1, %2 in %3", "when, how long and in which world: Yesterday, 2 h in Brass works").arg(when).arg(took).arg(visit.world)
                                      : qsTr("%1, %2 played", "when and how long: Yesterday, 2 h played").arg(when).arg(took)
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
            return qsTr("%Ln online", "", entry.players)
        return entry.status === "pinging" ? "" : qsTr("Offline")
    }

    implicitHeight: 360
    // What the pills, the name and the buttons need. Home gives the hero at least
    // this, so a long name on a short window never runs into the pills.
    // The pills and the quiet line over the buttons can come at any time, so there is always room for them: Play stays where it is.
    readonly property real neededHeight: pad + 24 + 14 + block.height + (quiet.visible ? 0 : quiet.room) + pad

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
    Accessible.name: qsTr("Last played: %1").arg(name)

    // The right-click menu, for the keyboard.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            hero.menuRequested(more, 0, more.height + 6)
            event.accepted = true
        }
    }

    TextMetrics {
        id: fullSize
        font.family: Theme.fontDisplay
        font.pixelSize: 58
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
        readonly property bool pictured: hero.instance !== null && String(hero.instance.cover).length > 0
        readonly property bool small: hero.instance !== null && !pictured && String(hero.instance.posterMark).startsWith("file:")
        source: !hero.instance || small ? "" : String(hero.poster).length > 0 ? hero.poster : pictured ? hero.instance.cover : Scenes.picture(Scenes.of(hero.instance))
        // Portal's own scenes hold what they show in the middle; a pack's picture usually a little lower.
        focusY: pictured ? 0.62 : 0.5
        scrim: 0.6

        // The art leans away from the cursor by a few pixels. Still when motion is reduced.
        readonly property bool follows: pointer.hovered && !Theme.reduceMotion
        panX: follows ? (pointer.point.position.x / Math.max(1, hero.width) - 0.5) * 2 : 0
        panY: follows ? (pointer.point.position.y / Math.max(1, hero.height) - 0.5) * 2 : 0

        Behavior on panX {
            enabled: !Theme.reduceMotion
            SmoothedAnimation { velocity: -1; duration: Theme.follow }
        }
        Behavior on panY {
            enabled: !Theme.reduceMotion
            SmoothedAnimation { velocity: -1; duration: Theme.follow }
        }
    }

    // A small picture the player chose is shown whole instead.
    Loader {
        anchors.fill: parent
        active: art.small
        sourceComponent: InstanceArt {
            instance: hero.instance
            layout: "banner"
            scrim: 0.5
            scrimFrom: 0.55
            scrimTone: Theme.obsidian
        }
    }
    // Point at the way back into a world, and the banner shows it. Read the first time it is asked for.
    Loader {
        id: glimpsed
        readonly property bool wanted: String(hero.glimpse).length > 0 && chip.visible && (chip.hovered || chip.visualFocus)
        // The one that has been shown stays until the way back leads elsewhere, so it fades out and not away.
        property url held
        property bool started: false
        onWantedChanged: {
            if (wanted) {
                held = hero.glimpse
                started = true
            }
        }
        Connections {
            target: hero
            function onGlimpseChanged() {
                glimpsed.started = false
                if (glimpsed.wanted) {
                    glimpsed.held = hero.glimpse
                    glimpsed.started = true
                }
            }
        }
        anchors.fill: parent
        active: started
        visible: opacity > 0
        // Not before it has been read, or the banner would go dark in between.
        readonly property bool shown: wanted && item !== null && item.ready
        opacity: shown ? 1 : 0
        sourceComponent: HomeArt {
            source: glimpsed.held
            scrim: art.scrim
            panX: art.panX
            panY: art.panY
        }

        Behavior on opacity {
            NumberAnimation { duration: Theme.slow; easing.type: Easing.InOutQuad }
        }
    }
    // The words stand down the left side, so that is where any picture gets dark.
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(hero.shade, 0.92) }
            GradientStop { position: 0.24; color: Theme.alpha(hero.shade, 0.82) }
            GradientStop { position: 0.42; color: Theme.alpha(hero.shade, 0.42) }
            GradientStop { position: 0.6; color: Theme.alpha(hero.shade, 0) }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: Theme.onArtRim
    }

    // The launch along the bottom edge of the banner, as on a card.
    LaunchLine {
        x: Theme.radiusLg
        anchors.bottom: parent.bottom
        width: parent.width - Theme.radiusLg * 2
        height: 3
        instance: hero.instance
        stays: true
    }

    Row {
        id: pills
        x: hero.pad
        y: hero.pad - 8
        spacing: 6

        StatusPill {
            visible: hero.launch.phase === "starting" || hero.launch.phase === "failed"
            text: hero.launch.word
            tone: hero.launch.tone
            iconName: hero.launch.phase === "failed" ? "triangle-alert" : ""
        }
        StatusPill {
            visible: hero.instance !== null && hero.instance.updateCount > 0 && !hero.busy
            text: hero.instance ? qsTr("%Ln updates", "", hero.instance.updateCount) : ""
            tone: Theme.onArt
            iconName: "arrow-up"
        }
        StatusPill {
            visible: hero.instance !== null && hero.instance.shareRole !== "" && hero.width >= 620
            text: hero.instance && hero.instance.shareRole === "owner" ? qsTr("Shared by you") : qsTr("Shared with you")
            tone: Theme.onArt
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
            objectName: "homeLastTime"
            width: Math.min(implicitWidth, block.width)
            height: 32
            text: hero.why
            role: "strong"
            font.pixelSize: 15
            color: Theme.onArt
            topPadding: 4
        }

        // The name opens the instance. An arrow after the last line shows it is a link.
        Item {
            id: titleHit
            objectName: "homeTitle"
            width: Math.min(title.contentWidth + 56, hero.width - hero.pad * 2)
            // The display face stands high in its line, so the lines are counted and the name set down
            // by what it stands high; otherwise it touches the line above and leaves a hole below.
            height: title.lineCount * title.lineHeight
            activeFocusOnTab: true
            readonly property bool hot: titleHover.hovered || activeFocus

            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Open %1").arg(hero.name)
            Accessible.description: qsTr("Mods, worlds, logs and settings")
            Accessible.onPressAction: hero.opened()

            Keys.onReturnPressed: hero.opened()
            Keys.onEnterPressed: hero.opened()
            Keys.onSpacePressed: hero.opened()

            HoverHandler {
                id: titleHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: hero.opened()
            }

            Label {
                id: title
                // Where the last line ends, for the arrow.
                property real tailX: 0

                y: Math.round(font.pixelSize * 0.2)
                width: hero.titleWidth
                text: hero.name
                role: "hero"
                font.pixelSize: hero.tight ? 44 : 58
                lineHeightMode: Text.FixedHeight
                lineHeight: Math.round(font.pixelSize * 1.14)
                color: Theme.onArt
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                onLineLaidOut: line => {
                    tailX = line.x + line.implicitWidth
                }
            }
            Icon {
                name: "arrow-right"
                size: hero.tight ? 28 : 36
                color: Theme.onArt
                x: title.tailX + (titleHit.hot ? 14 : 4)
                y: (title.lineCount - 1) * title.lineHeight + Math.round((title.lineHeight - size) / 2) + 3
                opacity: titleHit.hot ? 1 : 0

                Behavior on x {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }
            }

            FocusRing {
                visible: titleHit.activeFocus
                anchors.margins: -6
                ringRadius: Theme.radius
            }
            Tip {
                text: qsTr("Open: mods, worlds, logs and settings")
                shown: titleHover.hovered
                side: "top"
            }
        }

        Item { width: 1; height: 12 }

        Row {
            spacing: 18

            Label {
                text: {
                    const inst = hero.instance
                    if (!inst)
                        return ""
                    const parts = [inst.mcVersion]
                    if (String(inst.loader || "").length > 0)
                        parts.push(inst.loader)
                    // Less than an hour says nothing yet.
                    if (inst.playtime >= 3600)
                        parts.push(qsTr("%1 played").arg(Format.playtime(inst.playtime)))
                    return parts.join("    ")
                }
                font.pixelSize: 14
                color: Theme.onArtMuted
            }
            // The pictures the last visit left.
            Label {
                id: shotsWay
                objectName: "homeNewShots"
                visible: hero.newShots > 0
                text: qsTr("%Ln new screenshots", "", hero.newShots)
                font.pixelSize: 14
                font.weight: Font.Medium
                font.underline: shotsOver.hovered
                color: Theme.onArt
                rightPadding: 20
                activeFocusOnTab: visible
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: hero.shotsRequested()
                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) hero.shotsRequested() }
                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) hero.shotsRequested() }
                Keys.onSpacePressed: event => { if (!event.isAutoRepeat) hero.shotsRequested() }

                Icon {
                    name: "arrow-right"
                    size: 14
                    color: Theme.onArt
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                }
                HoverHandler {
                    id: shotsOver
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: hero.shotsRequested()
                }
                FocusRing {
                    visible: shotsWay.activeFocus
                    ringRadius: Theme.radiusSm
                }
            }
        }

        // One quiet line for what is different since last time. Hidden when nothing is.
        Item {
            id: quiet
            readonly property int room: 34
            width: parent.width
            height: visible ? room : 0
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

                            HomeFace {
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
                        color: Theme.onArt
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Row {
                    visible: hero.pendingText.length > 0 && (hero.friendsText.length === 0 || hero.width >= 900)
                    spacing: 7

                    Icon {
                        name: hero.pending && hero.pending.kind === "sync" ? "refresh-cw" : "download"
                        size: 14
                        color: Theme.onArtMuted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        width: Math.min(implicitWidth, block.width - 30)
                        text: hero.pendingText
                        role: "small"
                        color: Theme.onArtMuted
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }

        // After an evening with others: who, and the pictures.
        Item { width: 1; height: evening.visible ? 6 : 0 }
        EveningLine {
            id: evening
            width: parent.width
            inst: hero.instance
            onArt: true
            quiet: hero.launch.phase === "failed"
        }

        Item { width: 1; height: 22 }

        Row {
            id: actions
            height: 48
            spacing: 10

            HomePlayButton {
                id: playButton
                objectName: "homePlay"
                instance: hero.instance
                focus: true
                width: Math.max(hero.width < 620 ? 156 : 184, needed)
            }
            HomeArtButton {
                id: chip
                objectName: "homeChip1"
                readonly property var target: hero.chipTarget
                readonly property bool isServer: target !== null && target.kind === "server"
                readonly property real room: hero.width - hero.pad * 2 - playButton.width - more.width - actions.spacing * 2

                visible: target !== null && !hero.launch.aside && room >= 150
                width: Math.min(implicitWidth, Math.min(340, room))
                anchors.verticalCenter: parent.verticalCenter
                enabled: !hero.busy
                iconName: isServer ? "server" : "earth"
                // A world's own icon, or a server's favicon; a server without one gets its pixel pattern.
                picture: target !== null ? target.icon : ""
                view: !isServer && target !== null ? hero.chipView : ""
                glyph: isServer && String(target.icon).length === 0 ? target.address : ""
                text: hero.chipText(target)
                detail: hero.chipDetail(target)
                live: target !== null && target.status === "online"
                onClicked: hero.quickPlay(target)
            }
            IconButton {
                id: more
                objectName: "homeMore"
                extent: 48
                iconName: "ellipsis"
                onImage: true
                tip: qsTr("More")
                onClicked: hero.menuRequested(more, 0, more.height + 6)
                Accessible.onPressAction: clicked()

                // The same edge as the button beside it: on a dark picture the plate alone is not seen.
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radius
                    color: "transparent"
                    border.width: 1
                    border.color: more.hovered || more.visualFocus ? Theme.onArtLineStrong : Theme.onArtLine
                }
            }
        }
    }
}
