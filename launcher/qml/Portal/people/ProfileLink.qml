import QtQuick
import QtQuick.Templates as T
import Portal

// Somebody's name on another site: the site by its mark, the name as what counts. Pressing it opens the page there, or
// copies the name where there is no page to open. The check mark is the site's own: it verified who that is.
T.AbstractButton {
    id: link

    property string site
    property string mark
    property string name
    property string address
    // A channel's title, which is not its alone.
    property bool title: false
    // A Partner on Twitch, a verified account on Bluesky. Every link here is its owner's, and that alone earns no mark.
    property bool verified: false

    implicitHeight: 34
    implicitWidth: words.implicitWidth + 26
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScale : 1

    Accessible.role: address.length > 0 ? Accessible.Link : Accessible.Button
    Accessible.name: qsTr("%1 on %2").arg(name).arg(site)
    Accessible.description: tip.text
    Accessible.onPressAction: link.click()
    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }

    contentItem: Item {
        Row {
            id: words
            anchors.centerIn: parent
            spacing: 8
            SiteMark { anchors.verticalCenter: parent.verticalCenter; site: link.mark; size: 16 }
            Label { text: link.name; textFormat: Text.PlainText; role: "strong" }
            Icon { visible: link.verified; anchors.verticalCenter: parent.verticalCenter; name: "badge-check"; size: 16; color: Theme.accent }
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: link.down ? Theme.pressed : link.hovered ? Theme.hover : Theme.raised
        border.width: 1
        border.color: Theme.line
        Behavior on color { ColorAnimation { duration: Theme.instant } }
        FocusRing { visible: link.visualFocus }
    }
    Tip {
        id: tip
        text: (link.title ? qsTr("This is the channel's title. Others can use the same one.") : link.verified ? qsTr("Verified on %1").arg(link.site) : link.site) + "\n"
              + (link.address.length > 0 ? link.address : qsTr("Copy the name"))
        shown: link.hovered
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
