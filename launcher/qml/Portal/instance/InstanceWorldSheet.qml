import QtQuick
import Portal
import "../Format.js" as Format
import "../stats/StatsWords.js" as Words
import "InstanceWords.js" as InstanceWords

// Everything there is to know about one world, with the pictures taken in it on top.
Dialog {
    id: sheet

    property var worlds: null
    property var host: null
    property string folder: ""
    // Found again by its folder: renaming or playing it makes the list anew.
    readonly property var world: worlds ? worlds.all.find(w => w.folder === folder) ?? null : null
    property var counted: null
    property var place: null
    // The screenshot the player chose for it, when they did.
    property url chosen
    readonly property bool figures: counted !== null && counted !== undefined && counted.state === "ok"
    // All that was taken here, newest first, behind the one the player chose. That one may be from somewhere else.
    readonly property var taken: {
        if (!visible || !host)
            return []
        const all = host.detail.screenshots.all
        const here = place ? all.filter(s => s.placeKey === place.key) : []
        const first = String(chosen).length > 0 ? all.find(s => String(s.thumbnail) === String(chosen)) : undefined
        return first ? [first].concat(here.filter(s => s.shotId !== first.shotId)) : here
    }
    readonly property var pictures: taken.slice(0, 4)

    function show(which) {
        folder = which.folder
        open()
    }
    onWorldChanged: if (world === null) close()

    objectName: "worldSheet"
    width: Math.min(560, roomWide - 48)
    title: world ? world.name : ""
    subtitle: world ? [InstanceWords.mode(world.gameMode), InstanceWords.difficulty(world.difficulty).toLowerCase(), world.cheats ? qsTr("cheats on") : ""].filter(t => t.length > 0).join(", ") : ""

    component Fact: Item {
        id: fact
        property string label
        property string value
        property color ink: Theme.text
        default property alias extra: extraRow.data

        width: parent ? (parent.width - 24) / 2 : 0
        height: 46
        visible: value.length > 0
        Accessible.role: Accessible.StaticText
        Accessible.name: label + ": " + value

        Label {
            text: fact.label
            role: "caption"
            color: Theme.textMuted
        }
        Label {
            y: 18
            width: parent.width - extraRow.width - 4
            text: fact.value
            color: fact.ink
            elide: Text.ElideMiddle
        }
        Row {
            id: extraRow
            anchors.right: parent.right
            y: 10
        }
    }

    // The first one large, the next ones beside it.
    Row {
        id: gallery
        visible: sheet.pictures.length > 0
        width: parent.width
        height: visible ? 176 : 0
        spacing: 8
        readonly property int rest: Math.max(0, sheet.pictures.length - 1)
        readonly property real small: (height - 16) / 3

        Repeater {
            model: gallery.visible ? 1 : 0

            Picture {
                width: gallery.rest > 0 ? gallery.width - gallery.small * 16 / 9 - 8 : gallery.width
                height: gallery.height
                shot: sheet.pictures[0]
            }
        }
        Column {
            visible: gallery.rest > 0
            spacing: 8

            Repeater {
                model: gallery.rest

                Picture {
                    required property int index
                    width: gallery.small * 16 / 9
                    height: gallery.small
                    shot: sheet.pictures[index + 1] ?? null
                }
            }
        }
    }

    component Picture: Item {
        id: picture
        property var shot: null
        scale: tap.pressed ? Theme.pressScaleLarge : 1
        Accessible.role: Accessible.Button
        Accessible.name: shot ? qsTr("Screenshot, %1").arg(Format.ago(shot.taken)) : ""
        Accessible.onPressAction: look()
        activeFocusOnTab: true
        Keys.onPressed: event => {
            if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter && event.key !== Qt.Key_Space)
                return
            if (!event.isAutoRepeat)
                look()
            event.accepted = true
        }
        function look() {
            const id = shot.shotId
            const ids = sheet.taken.map(s => s.shotId)
            sheet.close()
            sheet.host.showShots(ids, id)
        }

        Cover {
            anchors.fill: parent
            radius: Theme.radius
            source: picture.shot ? picture.shot.thumbnail : ""
            decodeSize: picture.height > 100 ? Qt.size(960, 540) : Qt.size(384, 216)
            zoom: over.hovered ? Theme.artZoom : 1

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        HoverHandler {
            id: over
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            id: tap
            gesturePolicy: TapHandler.ReleaseWithinBounds
            onTapped: picture.look()
        }
        Tip {
            text: picture.shot ? Format.ago(picture.shot.taken) : ""
            shown: over.hovered || picture.activeFocus
        }
        FocusRing {
            visible: picture.activeFocus
        }
    }

    Item {
        visible: gallery.visible
        width: 1
        height: 4
    }
    Flow {
        width: parent.width
        spacing: 12

        Fact {
            label: qsTr("Seed")
            value: sheet.world ? sheet.world.seed : ""

            IconButton {
                objectName: "copySeed"
                extent: 28
                iconSize: 14
                iconName: "copy"
                tip: qsTr("Copy seed")
                onClicked: sheet.worlds.copySeed(sheet.world)
            }
        }
        Fact {
            label: qsTr("Last saved by")
            value: sheet.world && sheet.world.version.length > 0 ? (sheet.world.newer ? qsTr("%1, newer than this instance").arg(sheet.world.version) : qsTr("Minecraft %1").arg(sheet.world.version)) : ""
            ink: sheet.world && sheet.world.newer ? Theme.warning : Theme.text
        }
        Fact {
            label: qsTr("Last played")
            value: sheet.world ? Format.ago(sheet.world.lastPlayed) : ""
        }
        Fact {
            label: qsTr("Time in the world")
            value: !sheet.world || sheet.world.days < 0 ? "" : qsTr("Day %1").arg(InstanceWords.count(sheet.world.days + 1))
        }
        Fact {
            label: qsTr("Played for")
            value: sheet.figures && sheet.counted.seconds >= 60 ? Words.span(sheet.counted.seconds) : ""
        }
        Fact {
            label: qsTr("Blocks mined")
            value: sheet.figures && sheet.counted.mined > 0 ? Words.whole(sheet.counted.mined) : ""
        }
        Fact {
            label: qsTr("Size")
            value: sheet.world && sheet.world.size >= 0 ? InstanceWords.bytes(sheet.world.size) : ""
        }
        Fact {
            label: qsTr("Backups")
            value: !sheet.world ? "" : sheet.world.backups.length === 0 ? qsTr("None yet")
                 //: How many backups there are and when the last was made: "3 kept, last yesterday", "1 kept, last 2 hours ago"
                 : qsTr("%Ln kept, last %1", "", sheet.world.backups.length).arg(Format.agoInside(sheet.world.backups[0].when))
        }
        Fact {
            label: qsTr("Folder")
            value: sheet.world ? sheet.world.folder : ""

            IconButton {
                extent: 28
                iconSize: 14
                iconName: "folder-open"
                tip: qsTr("Open folder")
                onClicked: sheet.worlds.openFolder(sheet.world)
            }
        }
    }

    actions: [
        Button {
            visible: sheet.place !== null && sheet.place !== undefined
            variant: "ghost"
            iconName: "images"
            text: sheet.place ? qsTr("%Ln screenshots", "", sheet.place.count) : ""
            onClicked: {
                const key = sheet.place.key
                sheet.close()
                sheet.host.openPlace(key)
            }
        },
        Button {
            variant: "ghost"
            text: qsTr("Close")
            onClicked: sheet.close()
        },
        Button {
            iconName: "play"
            text: qsTr("Play")
            enabled: sheet.world !== null && sheet.world.busy.length === 0
            onClicked: {
                sheet.close()
                sheet.worlds.play(sheet.world)
            }
        }
    ]
}
