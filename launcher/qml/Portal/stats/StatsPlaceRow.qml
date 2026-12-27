import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// One world or server in the statistics, laid out as Home's Quick play: its picture, its name, its
// mode in capitals with the instance and the day it was played under it, and three figures in the
// columns StatsPlaceHeader names. A file that could not be read says so instead.
HomeRow {
    id: row

    // As Stats.game().places gives it.
    property var place: ({})
    property bool showInstance: false
    signal picked()

    readonly property bool readable: place.state === "ok"
    readonly property bool broken: place.state === "unreadable" || place.state === "tooBig"
    readonly property var inst: showInstance && place.instanceId ? Library.byId(place.instanceId) : null
    readonly property bool roomy: width >= 680

    // The numbers above are this place's alone.
    property bool selected: false

    height: 56
    clickable: readable
    // A file that could not be read is still a stop, so it can be heard; it opens nothing.
    activeFocusOnTab: true
    current: activeFocus

    Accessible.checkable: !showInstance
    Accessible.checked: selected

    Rectangle {
        visible: row.selected
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radius
        color: Theme.alpha(Qt.color(Theme.series[0]), Theme.dark ? 0.14 : 0.10)
        border.width: 1
        border.color: Theme.alpha(Qt.color(Theme.series[0]), 0.45)
    }
    onActivated: if (row.readable) row.picked()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Keys.onSpacePressed: activated()

    Accessible.role: Accessible.Button
    Accessible.name: [Words.placeName(place), Words.modeLabel(place.mode, place.hardcore), readable ? qsTr("%1 in the game").arg(Words.span(place.seconds))
                                                                         : place.state === "tooBig" ? qsTr("Statistics too big to read")
                                                                         : broken ? qsTr("Statistics could not be read") : qsTr("Nothing counted for your players yet")].filter(t => t.length > 0).join(", ")

    Rectangle {
        id: art
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        radius: Theme.radius
        color: Theme.raised
        border.width: String(row.place.icon || "").length > 0 ? 0 : 1
        border.color: Theme.line
        clip: true

        Cover {
            anchors.fill: parent
            radius: Theme.radius
            visible: String(row.place.icon || "").length > 0
            source: row.place.icon || ""
            pixelated: true
            decodeSize: Qt.size(72, 72)
        }
        // No picture: the mark of what it is, as Home's Quick play draws it.
        Icon {
            visible: String(row.place.icon || "").length === 0
            anchors.centerIn: parent
            name: row.place.kind === "world" ? "earth" : Words.placeIcon(row.place)
            size: 16
            color: Theme.textDim
        }
    }

    Label {
        x: 56
        y: 9
        width: parent.width - x - figures.width - 24
        text: Words.placeName(row.place)
        role: "strong"
        elide: Text.ElideRight
    }
    // The mode in capitals (Hardcore in red), the instance it is in, and when it was played.
    Row {
        id: sub
        x: 56
        y: 31
        width: parent.width - x - figures.width - 24
        spacing: 8


        readonly property string mode: Words.modeLabel(row.place.mode, row.place.hardcore)
                                       || (row.place.kind === "server" ? qsTr("Server") : row.place.kind === "realms" ? qsTr("Realm") : "")

        Label {
            visible: sub.mode.length > 0 && !row.broken
            text: sub.mode
            role: "meta"
            color: row.place.hardcore ? Theme.danger : Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Image {
            visible: row.inst !== null && !row.broken
            width: 14
            height: 14
            source: row.inst ? row.inst.icon : ""
            sourceSize: Qt.size(32, 32)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: about
            visible: text.length > 0
            // The name gives way, never the day.
            width: Math.min(implicitWidth, Math.max(0, sub.width - x - (day.visible ? day.implicitWidth + sub.spacing + 4 : 0)))
            text: row.broken ? (row.place.state === "tooBig" ? qsTr("Statistics too big to read") : qsTr("Statistics could not be read"))
                : row.inst ? row.inst.name : ""
            role: "small"
            color: row.broken ? Theme.warning : Theme.textDim
            elide: Text.ElideRight
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: day
            visible: text.length > 0
            leftPadding: about.visible ? 4 : 0
            text: !row.broken && row.place.lastPlayed > 0 ? Words.date(row.place.lastPlayed) : ""
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    // The figures, in columns the list's header names (StatsPlaceHeader).
    Row {
        id: figures
        visible: row.readable
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 0

        Repeater {
            model: row.roomy ? [Words.span(row.place.seconds), Words.count(row.place.mined), Words.whole(row.place.advancements)]
                             : [Words.span(row.place.seconds)]

            Label {
                required property var modelData
                width: 128
                horizontalAlignment: Text.AlignRight
                text: modelData
                role: "small"
                tabular: true
                color: Theme.textMuted
            }
        }
    }
}
