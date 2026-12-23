import QtQuick
import Portal
import "PeopleWords.js" as PeopleWords

// A badge at the size of the text it stands beside. Its own drawing, not the large one made small.
Item {
    id: mark

    property string badge
    property int years: 0
    property real size: 16
    readonly property var about: PeopleWords.badge(badge, years)

    width: size
    height: size

    Accessible.role: Accessible.Graphic
    Accessible.name: about.name

    Image {
        id: picture
        anchors.fill: parent
        visible: mark.about.known
        source: mark.about.known ? "../images/badges/" + mark.badge + (Theme.dark ? "-mark.png" : "-mark-light.png") : ""
        sourceSize: Qt.size(Math.ceil(mark.size * Screen.devicePixelRatio), Math.ceil(mark.size * Screen.devicePixelRatio))
        smooth: true
    }
    Icon {
        anchors.centerIn: parent
        visible: !mark.about.known
        name: "award"
        size: mark.size
        color: Theme.accentText
    }
    HoverHandler { id: over }
    Tip {
        text: mark.about.name
        shown: over.hovered
    }
}
