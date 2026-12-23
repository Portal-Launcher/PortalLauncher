import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util
import "reviews/ReviewWords.js" as ReviewWords

// One search result in the list: who it is, how popular, and what Install
// would do for the place you are installing to.
Item {
    id: row

    property var hit: null
    property string contextId: ""
    property bool current: false
    property bool showLoaders: true

    signal opened()
    signal installRequested(Item anchor)

    readonly property bool hot: hover.hovered
    readonly property bool faded: card.kind === "incompatible"
    readonly property real actionWidth: width < 620 ? 164 : 196
    readonly property real textLeft: 88
    readonly property real textWidth: Math.max(60, body.width - textLeft - actionWidth - 36 - star.width)

    implicitHeight: 112

    Accessible.role: Accessible.ListItem
    Accessible.name: hit ? hit.title : ""
    Accessible.description: hit ? qsTr("%1 by %2. %3").arg(Discover.sourceName(hit.source)).arg(hit.author).arg(card.statusText !== "" ? card.statusText : card.buttonText) : ""
    Accessible.onPressAction: row.opened()

    DiscoverCardState {
        id: card
        hit: row.hit
        contextId: row.contextId
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    Rectangle {
        id: body
        width: parent.width
        height: parent.height - 8
        radius: Theme.radiusLg
        color: row.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: row.current ? Theme.accent : row.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: row.current
            ringRadius: Theme.radiusLg
        }
    }
    MouseArea {
        anchors.fill: body
        onPressed: ahead.press()
        onClicked: row.opened()
    }
    DiscoverAhead {
        id: ahead
        hit: row.hit
        contextId: row.contextId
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
        anchors.verticalCenter: body.verticalCenter
        size: 56
        source: row.hit ? row.hit.icon : ""
        name: row.hit ? row.hit.title : ""
        opacity: row.faded ? 0.55 : 1
    }

    Label {
        id: title
        x: row.textLeft
        y: 14
        width: Math.min(implicitWidth, row.textWidth - mark.width - 14 - Math.min(author.implicitWidth, 96))
        text: row.hit ? row.hit.title : ""
        role: "title"
        color: row.faded ? Theme.textMuted : Theme.text
    }
    Label {
        id: author
        anchors.left: title.right
        anchors.leftMargin: 8
        anchors.baseline: title.baseline
        width: Math.max(0, Math.min(implicitWidth, row.textWidth - title.width - mark.width - 22))
        text: row.hit ? qsTr("by %1").arg(row.hit.author) : ""
        role: "small"
        color: Theme.textDim
    }
    DiscoverSourceMark {
        id: mark
        anchors.left: author.right
        anchors.leftMargin: 8
        anchors.verticalCenter: title.verticalCenter
        source: row.hit ? row.hit.source : ""
        alsoOn: row.hit ? row.hit.alsoOn : ""
    }

    // Two lines: a result is described, not teased.
    Label {
        x: row.textLeft
        y: 38
        width: row.textWidth
        text: row.hit ? row.hit.summary : ""
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.15
    }

    Row {
        id: stats
        x: row.textLeft
        y: 82
        height: 16
        spacing: 14

        Row {
            spacing: 5
            anchors.verticalCenter: parent.verticalCenter
            Icon {
                name: "download"
                size: 13
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: row.hit ? Util.shortCount(row.hit.downloads) : ""
                role: "meta"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        RatingMark {
            objectName: "resultRating"
            hit: row.hit
            anchors.verticalCenter: parent.verticalCenter
        }
        Row {
            visible: row.hit !== null && row.hit.follows >= 0
            spacing: 5
            anchors.verticalCenter: parent.verticalCenter
            Icon {
                name: "heart"
                size: 13
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: row.hit ? Util.shortCount(row.hit.follows) : ""
                role: "meta"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Row {
            spacing: 5
            anchors.verticalCenter: parent.verticalCenter
            Icon {
                name: "history"
                size: 13
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: row.hit ? Format.ago(row.hit.updated) : ""
                role: "meta"
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    // Categories, then loaders in their own colors. One text item, so a long
    // list simply elides.
    Label {
        id: friendsLine
        objectName: "resultFriends"
        visible: text.length > 0
        anchors.left: stats.right
        anchors.leftMargin: 18
        y: 82
        width: Math.min(implicitWidth, Math.max(0, body.width - 16 - stats.x - stats.width - 18))
        height: 16
        verticalAlignment: Text.AlignVCenter
        role: "meta"
        color: Theme.accentText
        // Somebody who is in it now is worth more than what somebody said once.
        readonly property string now: row.hit && row.hit.type === "modpack" && Friends.packsRevision >= 0 ? ReviewWords.playing(Friends.inPack(row.hit.id)) : ""
        text: now.length > 0 ? now : row.hit && Reviews.revision >= 0 ? ReviewWords.friends(Reviews.friendsSay(row.hit)) : ""
    }
    Label {
        visible: !friendsLine.visible
        anchors.left: stats.right
        anchors.leftMargin: 18
        y: 82
        width: Math.max(0, body.width - 16 - stats.x - stats.width - 18)
        height: 16
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.StyledText
        role: "meta"
        color: Theme.textDim
        text: {
            if (!row.hit)
                return ""
            const parts = row.hit.categories.slice(0, 3).map(c => Discover.categoryLabel(c))
            if (row.showLoaders) {
                for (const l of row.hit.loaders)
                    parts.push("<font color=\"" + Theme.loaderColor(l) + "\">" + Discover.loaderLabel(l) + "</font>")
            }
            return parts.join("&nbsp;&nbsp; ")
        }
    }

    // Beside the button, out of the way until the row is pointed at or starred.
    FavoriteStar {
        id: star
        objectName: "resultStar"
        anchors.right: action.left
        anchors.rightMargin: 4
        y: 17
        hit: row.hit
        reveal: row.hot || row.current
    }

    DiscoverAction {
        id: action
        anchors.right: body.right
        anchors.rightMargin: 16
        y: 14
        width: row.actionWidth
        buttonWidth: row.actionWidth < 180 ? 142 : 150
        card: card
        // A pack's version is named on its own page; a row keeps the button short.
        buttonText: card.kind === "install" && card.pack ? qsTr("Install") : card.buttonText
        emphasized: row.hot || row.current
        onInstallRequested: anchor => row.installRequested(anchor)
    }
}
