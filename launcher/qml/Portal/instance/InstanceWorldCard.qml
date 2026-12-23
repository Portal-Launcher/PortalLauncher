import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords
import "../stats/StatsWords.js" as Words

// One world: what it is, when it was last played and what the game counted in it, how big, and
// when it was backed up.
Item {
    id: card

    property var world: null
    property bool menuOpen: false
    // What Minecraft counted in this world (a place from Stats.game), and whether the cards beside it have a line for that.
    property var counted: null
    property bool showCounted: false

    // What was photographed here ({ key, count, last }), when that is certain.
    property var place: null
    // The screenshot the player chose for it, when they did.
    property url chosen
    // Which of Portal's scenes it shows without either.
    property int scene: -1

    readonly property url picture: String(chosen).length > 0 ? chosen : place ? place.last.thumbnail : ""

    function takeFocus() {
        playButton.forceActiveFocus(Qt.TabFocusReason)
    }

    signal aboutRequested()
    signal placeRequested()
    signal playRequested()
    signal backupRequested()
    signal menuRequested(Item anchor)
    // Friends can carry it on when nobody of you has time at the same moment.
    property bool canShare: false
    signal shareRequested()
    signal mapRequested()
    // The statistics with only this world in them.
    signal statsRequested()

    // Lit under the pointer, and while the keyboard is on one of its buttons.
    readonly property bool hot: hover.hovered || menuOpen || Pad.within(card)
    readonly property bool busy: world !== null && world.busy.length > 0
    readonly property var lastBackup: world && world.backups.length > 0 ? world.backups[0] : null

    // Saved by a newer game, and nothing to go back to since.
    readonly property string risk: qsTr("Playing it here can lose blocks and items this version does not know. Back it up first.")
    readonly property bool unsafe: world !== null && world.newer && (lastBackup === null || lastBackup.when < world.lastPlayed)

    implicitHeight: 118
    readonly property int artWidth: width >= 460 ? 210 : 150
    readonly property int wordsX: artWidth + 18
    visible: world !== null

    Accessible.role: Accessible.Grouping
    Accessible.name: world ? world.name : ""

    // The menu key, or X on a controller, from any of its buttons opens the card's menu.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            card.menuRequested(more)
            event.accepted = true
        }
    }

    HoverHandler {
        id: hover
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: card.menuRequested(more)
    }

    // Its newest screenshot, or the one the player chose. A click tells all about the world.
    Item {
        id: tile
        objectName: "worldAbout"
        width: card.artWidth
        height: 118
        scale: tileTap.pressed ? Theme.pressScaleLarge : 1
        activeFocusOnTab: card.world !== null
        Accessible.role: Accessible.Button
        Accessible.name: card.world ? qsTr("About %1").arg(card.world.name) : ""
        Accessible.onPressAction: card.aboutRequested()
        Keys.onPressed: event => {
            if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter && event.key !== Qt.Key_Space)
                return
            if (!event.isAutoRepeat)
                card.aboutRequested()
            event.accepted = true
        }

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        InstancePlaceArt {
            anchors.fill: parent
            picture: card.picture
            scene: card.scene
            zoom: tileHover.hovered || nameHover.hovered ? Theme.artZoom : 1
        }
        HoverHandler {
            id: tileHover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            id: tileTap
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: card.aboutRequested()
        }
        FocusRing {
            visible: tile.activeFocus
            ringRadius: Theme.radiusLg
        }

        // How many screenshots there are from here. A click shows them.
        T.AbstractButton {
            id: shots
            objectName: "worldPictures"
            visible: card.place !== null
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 6
            implicitWidth: shotsRow.implicitWidth + 16
            implicitHeight: 26
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            Accessible.role: Accessible.Button
            Accessible.name: shotsTip.text
            onClicked: card.placeRequested()
            // Space alone presses a plain button.
            Keys.onReturnPressed: event => {
                if (!event.isAutoRepeat)
                    shots.click()
                event.accepted = true
            }
            Keys.onEnterPressed: event => {
                if (!event.isAutoRepeat)
                    shots.click()
                event.accepted = true
            }

            HoverHandler {
                cursorShape: Qt.PointingHandCursor
            }
            Tip {
                id: shotsTip
                text: card.place ? qsTr("%Ln screenshots from here", "", card.place.count) : ""
                shown: shots.hovered || shots.visualFocus
            }
            background: Rectangle {
                radius: Theme.radiusSm
                color: shots.hovered || shots.pressed ? Theme.artPlateHover : Theme.artPlate

                FocusRing {
                    visible: shots.visualFocus
                    ringRadius: Theme.radiusSm
                }
            }
            contentItem: Item {
                Row {
                    id: shotsRow
                    anchors.centerIn: parent
                    spacing: 5
                    Icon {
                        name: "images"
                        size: 14
                        color: Theme.onArt
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: card.place ? InstanceWords.count(card.place.count) : ""
                        role: "small"
                        tabular: true
                        color: Theme.onArt
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }
    }

    // The small picture the game keeps of it, when there is no large one to show.
    Loader {
        id: mark
        x: card.wordsX
        anchors.verticalCenter: nameLabel.verticalCenter
        active: card.world !== null && String(card.picture).length === 0 && String(card.world.icon).length > 0
        width: active ? 20 : 0
        height: 20
        sourceComponent: Cover {
            radius: 4
            source: card.world.icon
            decodeSize: Qt.size(40, 40)
        }
    }
    Label {
        id: nameLabel
        x: card.wordsX + (mark.active ? 28 : 0)
        y: -2
        width: Math.min(implicitWidth, parent.width - x)
        text: card.world ? card.world.name : ""
        role: "heading"

        HoverHandler {
            id: nameHover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: card.aboutRequested()
        }
    }
    Row {
        x: card.wordsX
        y: 27

        // A world that a newer game has saved is the one thing worth knowing before playing it here.
        Label {
            visible: card.world !== null && card.world.newer
            width: Math.min(implicitWidth, card.width - card.wordsX)
            text: card.world ? qsTr("Saved by %1, newer than this instance").arg(card.world.version || qsTr("another version")) : ""
            role: "small"
            font.weight: Font.Medium
            color: Theme.warning

            HoverHandler {
                id: newerHover
            }
            Tip {
                text: card.risk
                shown: newerHover.hovered
            }
        }
        Label {
            visible: card.world !== null && !card.world.newer
            text: card.world ? InstanceWords.mode(card.world.gameMode) : ""
            role: "small"
            font.weight: Font.Medium
            color: card.world && card.world.gameMode === "hardcore" ? Theme.danger : Theme.textMuted
        }
        Label {
            visible: card.world !== null && !card.world.newer
            text: card.world ? [InstanceWords.difficulty(card.world.difficulty).toLowerCase(), card.world.cheats ? qsTr("cheats on") : "",
                                card.world.size >= 0 ? InstanceWords.bytes(card.world.size) : ""].filter(t => t.length > 0).map(t => ", " + t).join("") : ""
            role: "small"
            color: Theme.textMuted
        }
    }
    // What Minecraft counted in it: time, blocks mined and advancements, each with its own mark, and
    // what is new this week when that fits whole.
    Row {
        id: figures
        readonly property bool ok: card.counted !== null && card.counted !== undefined && card.counted.state === "ok"
        readonly property bool unreadable: card.counted !== null && card.counted !== undefined && (card.counted.state === "unreadable" || card.counted.state === "tooBig")
        x: card.wordsX
        y: 65
        width: parent.width - x
        visible: !card.busy && (ok || card.showCounted)
        spacing: 14
        // They are the way to the rest of what was counted there.
        activeFocusOnTab: ok
        Accessible.role: ok ? Accessible.Button : Accessible.StaticText
        Accessible.name: ok ? qsTr("Statistics of this world: %1 in the game, %2 blocks mined, %3 advancements").arg(Words.span(card.counted.seconds)).arg(Words.whole(card.counted.mined)).arg(Words.whole(card.counted.advancements))
                            : card.showCounted ? countedNone.text : ""
        Accessible.onPressAction: if (ok) card.statsRequested()
        Keys.onReturnPressed: event => { if (ok && !event.isAutoRepeat) card.statsRequested() }
        Keys.onEnterPressed: event => { if (ok && !event.isAutoRepeat) card.statsRequested() }
        Keys.onSpacePressed: event => { if (ok && !event.isAutoRepeat) card.statsRequested() }
        HoverHandler {
            id: figuresHover
            enabled: figures.ok
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            enabled: figures.ok
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: card.statsRequested()
        }

        Label {
            id: countedNone
            visible: card.showCounted && !figures.ok
            text: figures.unreadable ? qsTr("Statistics could not be read") : qsTr("Nothing counted yet")
            width: Math.max(0, Math.min(implicitWidth, figures.width))
            role: "small"
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter

            HoverHandler {
                id: noneHover
                enabled: figures.unreadable
            }
            Tip {
                text: card.counted && card.counted.state === "tooBig" ? qsTr("Its statistics file is too big to read") : qsTr("Minecraft may have been saving it. It is read again when the game closes.")
                shown: noneHover.hovered
            }
        }
        Repeater {
            model: figures.ok ? [
                { icon: "clock", text: Words.span(card.counted.seconds), tip: qsTr("Time in this world"), on: card.counted.seconds >= 60 },
                { icon: "pickaxe", text: Words.whole(card.counted.mined), tip: qsTr("Blocks mined"), on: card.counted.mined > 0 },
                { icon: "trophy", text: Words.whole(card.counted.advancements), tip: qsTr("Advancements"), on: card.counted.advancements > 0 }
            ].filter(f => f.on) : []

            Row {
                id: figure
                required property var modelData
                spacing: 5
                anchors.verticalCenter: parent.verticalCenter
                // A figure that does not fit whole is left out, not cut.
                opacity: x + width <= figures.width ? 1 : 0
                Icon {
                    name: modelData.icon
                    size: 12
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: modelData.text
                    role: "small"
                    tabular: true
                    color: figuresHover.hovered ? Theme.text : Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
                HoverHandler {
                    id: figureHover
                }
                Tip {
                    text: figure.modelData.tip
                    shown: figureHover.hovered && figure.opacity > 0
                }
            }
        }
    }
    Item {
        x: figures.x - 3
        y: figures.y - 1
        width: figures.childrenRect.width + 6
        height: figures.height + 2

        FocusRing {
            visible: figures.activeFocus
            ringRadius: Theme.radiusSm
        }
    }
    // Only when it fits whole.
    Label {
        readonly property real end: figures.childrenRect.width
        x: figures.x + end + 12
        y: figures.y
        visible: figures.visible && figures.ok && card.counted.recent > 0 && x + implicitWidth <= card.width
        text: figures.ok ? qsTr("%Ln new in the last 7 days", "", card.counted.recent) : ""
        role: "small"
        color: Theme.accentText
    }

    Row {
        id: buttons
        x: card.wordsX
        y: 90
        spacing: 6

        Button {
            id: playButton
            objectName: "worldPlay"
            size: "sm"
            // Backing it up comes first when playing it here could cost something.
            variant: card.unsafe ? "ghost" : "secondary"
            iconName: "play"
            text: qsTr("Play")
            tip: card.world && card.world.newer ? card.risk : qsTr("Start the game straight into this world")
            enabled: !card.busy
            onClicked: card.playRequested()
        }
        Button {
            objectName: "worldBackup"
            size: "sm"
            variant: card.unsafe ? "secondary" : "ghost"
            iconName: "archive"
            text: card.width - card.wordsX >= 230 ? qsTr("Back up") : ""
            tip: qsTr("Back up now")
            enabled: !card.busy
            onClicked: card.backupRequested()
        }
        IconButton {
            objectName: "worldMapButton"
            anchors.verticalCenter: parent.verticalCenter
            extent: 28
            iconName: "map"
            tip: qsTr("Map")
            onClicked: card.mapRequested()
        }
        IconButton {
            objectName: "worldTogether"
            visible: card.canShare
            anchors.verticalCenter: parent.verticalCenter
            extent: 28
            iconName: "users"
            tip: qsTr("Keep it going together")
            enabled: !card.busy
            onClicked: card.shareRequested()
        }
    }

    Label {
        id: kept

        readonly property string played: card.world ? Format.agoInside(card.world.lastPlayed) : ""
        readonly property string saved: card.lastBackup ? Format.agoInside(card.lastBackup.when) : ""
        readonly property bool never: card.world !== null && card.world.lastPlayed <= 0
        readonly property string both: never ? qsTr("Never played, backed up %1").arg(saved) : qsTr("Played %1, backed up %2").arg(played).arg(saved)

        x: card.wordsX
        y: 46
        width: parent.width - x
        role: "small"
        color: Theme.textMuted
        text: {
            if (!card.world)
                return ""
            if (card.world.busy === "backup")
                return qsTr("Backing up")
            if (card.world.busy === "restore")
                return qsTr("Restoring")
            if (card.world.busy === "copy")
                return qsTr("Copying")
            if (card.world.busy === "rename")
                return qsTr("Renaming")
            if (card.world.busy === "zip")
                return qsTr("Saving")
            if (!card.lastBackup)
                return never ? Format.ago(0) : qsTr("Played %1").arg(played)
            // Where there is no room for both, when it was backed up matters more.
            return whole.advanceWidth <= width ? both : qsTr("Backed up %1").arg(saved)
        }
        Accessible.name: card.busy || !card.lastBackup ? text : both

        TextMetrics {
            id: whole
            font: kept.font
            text: kept.both
        }
    }
    IconButton {
        id: more
        anchors.left: buttons.right
        anchors.leftMargin: 6
        anchors.verticalCenter: buttons.verticalCenter
        extent: 28
        iconName: "ellipsis"
        tip: qsTr("More")
        onClicked: card.menuRequested(more)
    }

    ProgressBar {
        visible: card.busy
        x: card.wordsX
        width: Math.min(260, parent.width - x)
        y: 72
        implicitHeight: 3
        indeterminate: card.world !== null && card.world.progress < 0
        value: card.world ? card.world.progress : 0
    }
}
