import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// What Statistics opens on: all the time played, over a picture of the pack that has most of it
// lately. It opens that pack's own statistics.
T.AbstractButton {
    id: lead

    property var play: ({})
    // The instance played most this week, or, when nothing was, of all time.
    property var instance: null
    property bool thisWeek: false

    readonly property int pad: width >= 720 ? 32 : 22
    readonly property bool hot: hovered || visualFocus
    // Your life, the number your profile says, where there is one: the instances added up count a copied one
    // twice and know nothing of a deleted one. Where more than one person plays, this page is about all of
    // them, and so is this.
    readonly property var life: (People.life.total || 0) >= 3600 && !People.life.shared ? People.life : null
    readonly property var parts: Words.spanParts(life ? life.total : play.total)
    // The instances' own counters reach back before the history did; that part is said.
    readonly property real before: life ? (life.total || 0) - (life.dated || 0) : play.before !== undefined ? play.before : Math.max(0, (play.total || 0) - (play.seconds || 0))
    readonly property string about: life && before >= 3600 ? qsTr("%1 of it timed by Portal").arg(Words.span(life.dated))
        : before >= 3600 && (play.first || 0) > 0
        ? qsTr("%1 of it from before %2").arg(Words.span(before)).arg(new Date(play.first).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
        : (play.sessions || 0) > 0 ? qsTr("In %1").arg(Words.sessions(play.sessions)) : ""
    readonly property string spoken: [qsTr("Played"), parts[0] + " " + parts[1], about].filter(t => t.length > 0).join(", ")

    implicitHeight: 260
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    // Qt presses a button on Space alone.
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
    enabled: instance !== null
    Accessible.role: Accessible.Button
    Accessible.name: spoken
    Accessible.description: instance ? qsTr("Opens the statistics of %1").arg(instance.name) : ""

    background: Item {
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.obsidian
        }
        InstanceArt {
            anchors.fill: parent
            instance: lead.instance
            layout: "banner"
            decodeSize: Qt.size(1600, 900)
            zoom: lead.hot ? 1.02 : 1
            scrim: 0.55
            scrimFrom: 0.4
            scrimTone: Theme.obsidian

            Behavior on zoom {
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        // The figures stand down the left side, so that is where any picture gets dark.
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.86) }
                GradientStop { position: 0.42; color: Theme.alpha(Theme.obsidian, 0.6) }
                GradientStop { position: 0.72; color: Theme.alpha(Theme.obsidian, 0) }
                // Behind the name of the pack at the right.
                GradientStop { position: 0.88; color: Theme.alpha(Theme.obsidian, 0.5) }
                GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.7) }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusLg
            color: "transparent"
            border.width: 1
            border.color: lead.hot ? Theme.onArtLineStrong : Theme.onArtRim
        }
        FocusRing {
            visible: lead.visualFocus
            ringRadius: Theme.radiusLg
        }
    }

    contentItem: Item {
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }

        Column {
            x: lead.pad
            width: parent.width - lead.pad * 2
            anchors.bottom: parent.bottom
            anchors.bottomMargin: lead.pad - 4
            spacing: 4

            Label {
                text: lead.life ? qsTr("Total time played") : qsTr("Played in your library")
                role: "strong"
                font.pixelSize: 14
                color: Theme.onArt
            }
            Label {
                width: parent.width
                text: lead.parts[0] + " " + lead.parts[1]
                role: "hero"
                font.pixelSize: lead.width >= 720 ? 72 : 52
                tabular: true
                color: Theme.onArt
            }
            Label {
                visible: text.length > 0
                width: parent.width
                text: lead.about
                font.pixelSize: 14
                color: Theme.onArtMuted
            }
        }

        // Whose picture this is, at the foot of it.
        Column {
            visible: lead.instance !== null && lead.width >= 720
            anchors.right: parent.right
            anchors.rightMargin: lead.pad
            anchors.bottom: parent.bottom
            anchors.bottomMargin: lead.pad - 4
            spacing: 1

            Label {
                anchors.right: parent.right
                text: lead.thisWeek ? qsTr("Most this week") : qsTr("Most of all")
                role: "small"
                color: Theme.onArtMuted
            }
            Row {
                anchors.right: parent.right
                spacing: 8

                Label {
                    width: Math.min(implicitWidth, lead.width * 0.34)
                    text: lead.instance ? lead.instance.name : ""
                    role: "title"
                    color: Theme.onArt
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "arrow-right"
                    size: 16
                    color: Theme.onArt
                }
            }
        }
    }
}
