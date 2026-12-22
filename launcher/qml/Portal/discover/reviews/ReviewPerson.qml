import QtQuick
import Portal
import Portal.Backend
import "../../friends"

// Who wrote a review: their face, their name, and what they are to the reader. Pressing it opens their profile.
Item {
    id: person

    property var by: ({})
    property string line: ""

    readonly property bool opens: typeof People !== "undefined" && by.id !== undefined
    readonly property string bond: by.relation === "friend" ? qsTr("Friend") : by.follows === true ? qsTr("Following") : by.relation === "self" ? qsTr("You") : ""

    function open() {
        if (opens)
            People.open(by.id, by.name)
    }

    implicitWidth: words.x + words.implicitWidth
    implicitHeight: 40
    activeFocusOnTab: opens

    Accessible.role: opens ? Accessible.Button : Accessible.StaticText
    Accessible.name: bond !== "" ? qsTr("%1, %2").arg(by.name || "").arg(bond) : by.name || ""
    Accessible.description: line
    Accessible.onPressAction: open()

    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()
    Keys.onSpacePressed: open()

    HoverHandler {
        id: hover
        enabled: person.opens
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: person.opens
        onTapped: person.open()
    }

    FriendAvatar {
        id: face
        anchors.verticalCenter: parent.verticalCenter
        size: 36
        name: person.by.name || ""
        minecraftUuid: person.by.id || ""
        bust: true
    }
    Column {
        id: words
        x: 48
        width: parent.width - x
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Row {
            width: parent.width
            spacing: 8

            Label {
                width: Math.min(implicitWidth, parent.width - (bondWord.visible ? bondWord.width + 8 : 0))
                text: person.by.name || ""
                role: "strong"
                font.weight: Font.DemiBold
                font.underline: person.opens && hover.hovered
            }
            Label {
                id: bondWord
                visible: text !== ""
                anchors.baseline: parent.children[0].baseline
                text: person.bond
                role: "small"
                color: Theme.accentText
            }
        }
        Label {
            width: parent.width
            text: person.line
            role: "small"
            color: Theme.textMuted
        }
    }
    FocusRing {
        visible: person.activeFocus
        ringRadius: Theme.radius
    }
}
