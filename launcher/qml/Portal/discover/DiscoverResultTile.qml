import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// One search result in the grid: the same facts as the list row, stacked.
Item {
    id: tile

    property var hit: null
    property string contextId: ""
    property bool current: false

    signal opened()
    signal installRequested(Item anchor)

    readonly property bool hot: hover.hovered
    readonly property bool faded: card.kind === "incompatible"

    implicitHeight: 214

    Accessible.role: Accessible.ListItem
    Accessible.name: hit ? hit.title : ""
    Accessible.description: hit ? qsTr("%1 by %2. %3").arg(Discover.sourceName(hit.source)).arg(hit.author).arg(card.statusText !== "" ? card.statusText : card.buttonText) : ""
    Accessible.onPressAction: tile.opened()

    DiscoverCardState {
        id: card
        hit: tile.hit
        contextId: tile.contextId
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: Theme.radiusLg
        color: tile.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: tile.current ? Theme.accent : tile.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: tile.current
            ringRadius: Theme.radiusLg
        }
    }
    MouseArea {
        anchors.fill: body
        onPressed: ahead.press()
        onClicked: tile.opened()
    }
    DiscoverAhead {
        id: ahead
        hit: tile.hit
        contextId: tile.contextId
        hovered: hover.hovered
    }

    // What moves into the project's header when this result is opened.
    readonly property Item flightIcon: icon
    readonly property Item flightTitle: title
    // Where the result's menu opens, for the Menu key and a controller: under the button.
    readonly property Item offerAnchor: action

    DiscoverIcon {
        id: icon
        x: 16
        y: 16
        size: 48
        source: tile.hit ? tile.hit.icon : ""
        name: tile.hit ? tile.hit.title : ""
        opacity: tile.faded ? 0.55 : 1
    }
    Label {
        id: title
        x: 76
        y: 18
        width: parent.width - x - 16 - star.width
        text: tile.hit ? tile.hit.title : ""
        role: "title"
        color: tile.faded ? Theme.textMuted : Theme.text
    }
    FavoriteStar {
        id: star
        objectName: "tileStar"
        anchors.right: parent.right
        anchors.rightMargin: 8
        y: 10
        hit: tile.hit
        reveal: tile.hot || tile.current
    }
    Label {
        id: author
        x: 76
        y: 41
        width: Math.min(implicitWidth, parent.width - x - 16 - mark.width - 8)
        text: tile.hit ? qsTr("by %1").arg(tile.hit.author) : ""
        role: "small"
        color: Theme.textDim
    }
    DiscoverSourceMark {
        id: mark
        anchors.left: author.right
        anchors.leftMargin: 8
        anchors.verticalCenter: author.verticalCenter
        source: tile.hit ? tile.hit.source : ""
        alsoOn: tile.hit ? tile.hit.alsoOn : ""
    }

    Label {
        x: 16
        y: 76
        width: parent.width - 32
        text: tile.hit ? tile.hit.summary : ""
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.25
    }

    Row {
        x: 16
        y: 122
        height: 16
        spacing: 12

        Icon {
            name: "download"
            size: 13
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: tile.hit ? Util.shortCount(tile.hit.downloads) : ""
            role: "small"
            tabular: true
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        // Where somebody has rated it, that takes the place of how many follow it: the row has room for three.
        RatingMark {
            id: rated
            objectName: "tileRating"
            hit: tile.hit
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            visible: !rated.known && tile.hit !== null && tile.hit.follows >= 0
            name: "heart"
            size: 13
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: !rated.known && tile.hit !== null && tile.hit.follows >= 0
            text: tile.hit ? Util.shortCount(tile.hit.follows) : ""
            role: "small"
            tabular: true
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            name: "history"
            size: 13
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            text: tile.hit ? Format.ago(tile.hit.updated) : ""
            role: "small"
            color: Theme.textMuted
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    DiscoverAction {
        id: action
        x: 16
        y: 150
        width: parent.width - 32
        buttonWidth: width
        alignRight: false
        captionLines: 1
        card: card
        emphasized: tile.hot || tile.current
        onInstallRequested: anchor => tile.installRequested(anchor)
    }
}
