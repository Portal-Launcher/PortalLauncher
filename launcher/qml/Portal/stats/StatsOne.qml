import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words
import "../Format.js" as Format
import "../instance"

// One instance picked on the statistics page: who it is, whether it counts with the others, and under that the same
// statistics its own page shows.
Item {
    id: one

    required property string instanceId
    property int gutter: 28
    property real usable: width - gutter * 2
    property real under: 0
    property bool active: true

    readonly property var instance: {
        Library.revision
        return Library.byId(instanceId)
    }
    readonly property var play: {
        Stats.revision
        return Stats.play(instanceId)
    }
    readonly property bool hidden: {
        Stats.revision
        return Stats.hidden(instanceId)
    }

    signal navigate(string page, var args)

    function probe() { return view.probe() }

    InstanceStatsTab {
        id: view
        anchors.fill: parent
        built: true
        host: QtObject {
            readonly property var instance: one.instance
            readonly property bool active: one.active
            readonly property string tab: "stats"
            readonly property real fullInset: one.under + strip.height
            readonly property real inset: one.under + strip.height
            readonly property int gutter: one.gutter
            readonly property real usable: one.usable
            readonly property var detail: ({ settings: { values: { noPortalAgent: Stats.serversOff(one.instanceId) } } })
            function openTab(key) { one.navigate("instance", { id: one.instanceId, tab: key }) }
            function navigate(page, args) { one.navigate(page, args) }
        }
    }

    // Stays at the top as the rest scrolls under it.
    Rectangle {
        id: strip
        y: one.under
        width: parent.width
        height: 84
        color: Theme.window

        InstanceArt {
            id: art
            x: one.gutter
            y: 12
            width: 107
            height: 60
            radius: Theme.radius
            instance: one.instance
            decodeSize: Qt.size(256, 144)
        }
        Label {
            anchors.left: art.right
            anchors.leftMargin: 16
            anchors.right: ways.left
            anchors.rightMargin: 16
            y: 20
            text: one.instance ? one.instance.name : ""
            role: "title"
        }
        Label {
            anchors.left: art.right
            anchors.leftMargin: 16
            anchors.right: ways.left
            anchors.rightMargin: 16
            y: 48
            text: [one.play.seconds >= 60 ? qsTr("%1 played").arg(Words.span(one.play.seconds)) : qsTr("Not played yet"),
                   one.play.lastStart > 0 ? qsTr("Last played %1").arg(Format.agoInside(one.play.lastStart)) : "",
                   one.hidden ? qsTr("Not in your statistics") : ""].filter(s => s.length > 0).join("  ·  ")
            role: "small"
            color: Theme.textMuted
        }
        Row {
            id: ways
            anchors.right: parent.right
            anchors.rightMargin: one.gutter
            anchors.verticalCenter: art.verticalCenter
            spacing: 8

            Button {
                objectName: "statsOneHide"
                visible: one.usable >= 560
                iconName: one.hidden ? "eye" : "eye-off"
                text: one.hidden ? qsTr("Count it again") : qsTr("Leave it out")
                tip: one.hidden ? qsTr("Put it back into the statistics of all your instances") : qsTr("Leave it out of the statistics of all your instances")
                onClicked: Stats.hide(one.instanceId, !one.hidden)
            }
            IconButton {
                visible: one.usable < 560
                iconName: one.hidden ? "eye" : "eye-off"
                tip: one.hidden ? qsTr("Count it again") : qsTr("Leave it out")
                onClicked: Stats.hide(one.instanceId, !one.hidden)
            }
            Button {
                objectName: "statsOneOpen"
                trailingIconName: "arrow-right"
                text: qsTr("Open")
                onClicked: one.navigate("instance", { id: one.instanceId })
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: view.scrollY > 2 ? 1 : 0
            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
    }
}
