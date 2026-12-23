import QtQuick
import QtQuick.Templates as T
import Portal

// Somebody's name on another site: the site quietly, the name as what counts. Pressing it opens the page there, or
// copies the name where there is no page to open. The mark says that its owner signed in there.
T.AbstractButton {
    id: link

    property string site
    property string name
    property string address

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
            Label { text: link.site; color: Theme.textMuted }
            Label { text: link.name; textFormat: Text.PlainText; role: "strong" }
            Icon { anchors.verticalCenter: parent.verticalCenter; name: "badge-check"; size: 16; color: Theme.accent }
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
        text: qsTr("Checked: its owner signed in there.") + "\n" + (link.address.length > 0 ? link.address : qsTr("Copy the name"))
        shown: link.hovered
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
