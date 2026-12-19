import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// A compact result for the front page shelves. The description gets two lines
// across the whole card; the action sits on the bottom row.
Item {
    id: pick

    property var hit: null
    property string contextId: ""
    // weekly, updated, follows: which number the shelf is about
    property string stat: "weekly"

    signal opened()
    signal installRequested(Item anchor)
    signal instanceRequested(string instanceId)

    readonly property bool hot: hover.hovered || activeFocus

    implicitHeight: 106
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: hit ? hit.title : ""
    Accessible.description: hit ? hit.summary : ""
    Accessible.onPressAction: pick.opened()

    Keys.onReturnPressed: event => event.modifiers & Qt.ControlModifier ? pick.act() : pick.opened()
    Keys.onEnterPressed: event => event.modifiers & Qt.ControlModifier ? pick.act() : pick.opened()
    Keys.onSpacePressed: pick.opened()
    // The key people already know for keeping something.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier)) {
            star.toggle()
            event.accepted = true
        } else if (event.key === Qt.Key_Menu) {
            pick.offer()
            event.accepted = true
        }
    }

    function act() {
        if (card.kind === "failed")
            Discover.retry(card.job)
        else if (card.primary)
            pick.installRequested(button)
    }

    // The Menu key, and a controller's X: what the button and the star do, under the button.
    property var offerMenu: null
    function offer() {
        if (!offerMenu) {
            const component = Qt.createComponent("DiscoverResultMenu.qml")
            if (component.status !== Component.Ready) {
                console.warn(component.errorString())
                return
            }
            offerMenu = component.createObject(pick, { act: () => pick.act(), openInstance: id => pick.instanceRequested(id) })
        }
        offerMenu.hit = pick.hit
        offerMenu.contextId = pick.contextId
        const anchor = button.visible ? button : side
        offerMenu.popup(anchor, 0, anchor.height + 6)
    }

    DiscoverCardState {
        id: card
        hit: pick.hit
        contextId: pick.contextId
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    Rectangle {
        id: body
        anchors.fill: parent
        radius: Theme.radiusLg
        color: pick.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: pick.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: pick.activeFocus
            ringRadius: Theme.radiusLg
        }
    }
    MouseArea {
        anchors.fill: parent
        onPressed: ahead.press()
        onClicked: pick.opened()
    }
    DiscoverAhead {
        id: ahead
        hit: pick.hit
        contextId: pick.contextId
        hovered: hover.hovered
    }

    // What moves into the project's header when this card is opened.
    readonly property Item flightIcon: icon
    readonly property Item flightTitle: title

    // Why an install failed is said on the button's tip; the keyboard on the card shows it too.
    Tip {
        text: card.kind === "failed" ? card.caption : ""
        shown: pick.activeFocus
    }

    DiscoverIcon {
        id: icon
        x: 14
        y: 14
        size: 48
        source: pick.hit ? pick.hit.icon : ""
        name: pick.hit ? pick.hit.title : ""
    }

    FavoriteStar {
        id: star
        objectName: "pickStar"
        anchors.right: parent.right
        anchors.rightMargin: 6
        y: 6
        glyphSize: 15
        hit: pick.hit
        reveal: pick.hot
    }
    Label {
        id: title
        x: 74
        y: 12
        width: parent.width - x - 14 - star.width
        text: pick.hit ? pick.hit.title : ""
        role: "strong"
        font.weight: Font.DemiBold
    }
    Label {
        x: 74
        y: 32
        width: parent.width - x - 14
        text: pick.hit ? pick.hit.summary : ""
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.1
    }
    Row {
        x: 74
        y: 74
        height: 16
        spacing: 8
        width: parent.width - x - side.width - 28

        DiscoverSourceMark {
            anchors.verticalCenter: parent.verticalCenter
            source: pick.hit ? pick.hit.source : ""
            alsoOn: pick.hit ? pick.hit.alsoOn : ""
            size: 12
        }
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: pick.stat === "updated" ? "history" : pick.stat === "weekly" ? "trending-up" : "download"
            size: 12
            color: Theme.textDim
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: {
                if (!pick.hit)
                    return ""
                if (pick.stat === "updated")
                    return Format.ago(pick.hit.updated)
                if (pick.stat === "weekly")
                    return qsTr("%1 this week").arg(Util.shortCount(pick.hit.weekly))
                return Util.shortCount(pick.hit.downloads)
            }
            role: "meta"
            color: Theme.textDim
        }
    }

    Item {
        id: side
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        width: button.visible ? button.width : standing.width
        height: 28

        Button {
            id: button
            visible: card.primary || card.kind === "failed"
            size: "sm"
            focusPolicy: Qt.NoFocus
            variant: pick.hot && card.kind !== "failed" ? "primary" : "secondary"
            text: card.kind === "pick" ? qsTr("Add") : card.kind === "install" && card.pack ? qsTr("Install") : card.buttonText
            tip: card.kind === "failed" ? card.caption : card.kind === "pick" ? qsTr("Choose an instance") : card.caption
            onClicked: pick.act()
        }
        Row {
            id: standing
            visible: !button.visible
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Spinner {
                visible: card.kind === "working" || card.kind === "queued"
                running: visible
                size: 14
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: card.kind === "installed"
                name: "circle-check"
                size: 15
                color: Theme.positive
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: card.kind === "working" ? qsTr("%1%").arg(Math.round(card.progress * 100)) : card.kind === "queued" ? qsTr("Queued") : card.kind === "installed" ? (card.pack ? qsTr("In library") : qsTr("Installed")) : ""
                role: "small"
                tabular: true
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
