import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// The changelog tab: what changed in each version, newest first.
ListView {
    id: log

    property var project: null
    property int gutter: 28

    readonly property real columnWidth: Math.min(width - gutter * 2, 760)
    readonly property string sheet: "<style>ul { margin-top: 2px; margin-bottom: 2px; } li { margin-bottom: 3px; }</style>"

    clip: true
    model: project ? project.versions : 0
    boundsBehavior: Flickable.StopAtBounds
    bottomMargin: 40
    spacing: 0
    cacheBuffer: 600

    // A tab stop of its own: the entries are plain text, so this is how the
    // keyboard reads down the list.
    activeFocusOnTab: true

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Changelog")

    Keys.onPressed: event => scroller.key(event)

    SmoothWheel {
        flickable: log
    }

    DiscoverFocusScroll {
        id: scroller
        view: log
    }

    ScrollBar.vertical: ScrollBar {}

    // Parented to the view itself, since anything declared here scrolls with the list.
    FocusRing {
        parent: log
        anchors.margins: 2
        ringRadius: Theme.radiusLg
        visible: log.activeFocus
    }

    // Waiting for the page to arrive.
    Column {
        visible: log.project === null
        x: log.gutter
        spacing: 12

        Repeater {
            model: log.project === null ? 4 : 0

            Column {
                width: log.columnWidth
                spacing: 8

                Skeleton { width: 160; height: 16 }
                Skeleton { width: parent.width * 0.8; height: 12 }
                Skeleton { width: parent.width * 0.65; height: 12 }
            }
        }
    }

    delegate: Item {
        id: entry

        required property var modelData
        required property int index

        readonly property color channelColor: modelData.channel === "release" ? Theme.positive : modelData.channel === "beta" ? Theme.warning : Theme.danger

        width: log.width
        height: head.height + words.implicitHeight + 28

        Item {
            id: card
            x: log.gutter
            width: log.columnWidth
            height: parent.height

            Rectangle {
                visible: entry.index > 0
                width: parent.width
                height: 1
                color: Theme.line
            }
            Row {
                id: head
                y: 14
                height: 24
                spacing: 10

                Rectangle {
                    width: 8
                    height: 8
                    radius: 4
                    color: entry.channelColor
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: entry.modelData.number
                    role: "title"
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: entry.modelData.channel
                    role: "meta"
                    color: entry.channelColor
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: Util.day(entry.modelData.published)
                    role: "small"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: Util.versionRange(entry.modelData.gameVersions)
                    role: "meta"
                    color: Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Label {
                id: words
                y: head.y + head.height + 6
                width: parent.width
                text: log.sheet + entry.modelData.changelog
                textFormat: Text.RichText
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                color: Theme.textMuted
                lineHeight: 1.25
            }
        }
    }
}
