import QtQuick
import Portal
import Portal.Backend

// The badges somebody shows, as things in a row. On your own page one more place at the end opens the choice of them.
//
//     BadgeShelf { badges: profile.badges; size: 56; tone: keyLight; own: true }
Row {
    id: shelf

    property var badges: []            // [{ id, at, n }], as the service sends them
    property real size: 60
    property color tone: Theme.accent
    property bool own: false
    property bool onArt: false

    readonly property int have: own && People.mine.badges ? People.mine.badges.length : 0
    readonly property int fresh: own && People.mine.badges ? People.mine.badges.filter(b => b.isNew).length : 0

    spacing: 6

    Repeater {
        model: shelf.badges

        BadgeObject {
            required property var modelData
            objectName: "badge-" + modelData.id
            badge: modelData.id
            at: modelData.at || 0
            years: modelData.n || 0
            own: shelf.own
            size: shelf.size
            tone: shelf.tone
        }
    }
    Button {
        objectName: "badgesChoose"
        visible: shelf.own && People.mine.state === "ready"
        anchors.verticalCenter: parent.verticalCenter
        variant: shelf.fresh > 0 ? "primary" : "ghost"
        onArt: shelf.onArt && shelf.fresh === 0
        size: "sm"
        iconName: "award"
        text: shelf.fresh === 1 ? qsTr("New badge") : shelf.fresh > 1 ? qsTr("%Ln new badges", "", shelf.fresh) : qsTr("Badges")
        onClicked: People.showBadges()
    }
}
