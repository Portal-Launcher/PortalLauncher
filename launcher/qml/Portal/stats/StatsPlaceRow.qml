import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// One world or server in the statistics: its picture, its name and kind, and three figures.
// A file that could not be read says so instead.
HomeRow {
    id: row

    // As Stats.game().places gives it.
    property var place: ({})
    property bool showInstance: false
    signal picked()

    readonly property bool readable: place.state === "ok"
    readonly property bool broken: place.state === "unreadable" || place.state === "tooBig"
    readonly property var inst: showInstance && place.instanceId ? Library.byId(place.instanceId) : null
    readonly property bool roomy: width >= 620

    // The numbers above are this place's alone.
    property bool selected: false

    height: 56
    clickable: readable
    activeFocusOnTab: readable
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
    onActivated: row.picked()
    Keys.onReturnPressed: activated()
    Keys.onEnterPressed: activated()
    Keys.onSpacePressed: activated()

    Accessible.role: Accessible.Button
    Accessible.name: [Words.placeName(place), Words.modeLabel(place.mode, place.hardcore), readable ? qsTr("%1 in the game").arg(Words.span(place.seconds)) : qsTr("Could not be read")].filter(t => t.length > 0).join(", ")

    Rectangle {
        id: art
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 36
        height: 36
        radius: 8
        color: Theme.raised
        clip: true

        Loader {
            anchors.fill: parent
            active: row.place.kind === "world" && String(row.place.icon || "").length === 0
            sourceComponent: PixelGlyph {
                name: row.place.folder || ""
                cornerRadius: 8
            }
        }
        Cover {
            anchors.fill: parent
            radius: 8
            visible: String(row.place.icon || "").length > 0
            source: row.place.icon || ""
            pixelated: true
            decodeSize: Qt.size(72, 72)
        }
        Icon {
            visible: row.place.kind !== "world"
            anchors.centerIn: parent
            name: Words.placeIcon(row.place)
            size: 16
            color: Theme.textMuted
        }
    }

    Column {
        x: 56
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - figures.width - 20
        spacing: 2

        Row {
            spacing: 8
            width: parent.width

            Label {
                id: name
                width: Math.min(implicitWidth, parent.width - (mode.visible ? mode.width + 8 : 0))
                text: Words.placeName(row.place)
                role: "strong"
                elide: Text.ElideRight
            }
            Rectangle {
                id: mode
                visible: modeText.text.length > 0
                width: modeText.implicitWidth + 10
                height: 18
                radius: 4
                anchors.verticalCenter: name.verticalCenter
                color: row.place.hardcore ? Theme.alpha(Theme.danger, 0.14) : Theme.alpha(Theme.text, 0.07)

                Label {
                    id: modeText
                    anchors.centerIn: parent
                    text: Words.modeLabel(row.place.mode, row.place.hardcore) || (row.place.kind === "server" ? qsTr("Server") : row.place.kind === "realms" ? qsTr("Realm") : "")
                    role: "caption"
                    color: row.place.hardcore ? Theme.danger : Theme.textMuted
                }
            }
        }
        Label {
            width: parent.width
            text: row.broken ? (row.place.state === "tooBig" ? qsTr("Too big to read") : qsTr("Could not be read. Minecraft may have been saving it."))
                : [row.inst ? row.inst.name : "", row.place.lastPlayed > 0 ? qsTr("Played %1").arg(Words.date(row.place.lastPlayed)) : ""].filter(t => t.length > 0).join(", ")
            role: "small"
            color: row.broken ? Theme.warning : Theme.textDim
            elide: Text.ElideRight
        }
    }

    Row {
        id: figures
        visible: row.readable
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 20

        Repeater {
            model: row.roomy ? [
                { icon: "clock", text: Words.spanShort(row.place.seconds) },
                { icon: "pickaxe", text: Words.count(row.place.mined) },
                { icon: "trophy", text: Words.whole(row.place.advancements) }
            ] : [{ icon: "clock", text: Words.spanShort(row.place.seconds) }]

            Row {
                required property var modelData
                spacing: 5

                Icon {
                    name: modelData.icon
                    size: 12
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    width: Math.max(implicitWidth, 46)
                    text: modelData.text
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }
}
