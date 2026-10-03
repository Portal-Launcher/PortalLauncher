import QtQuick
import QtQuick.Templates as T
import Portal

// A quiet inline action: a few words that do something when clicked.
T.AbstractButton {
    id: link

    property string iconName: ""
    property string trailingIconName: ""
    property color tone: Theme.accentText

    implicitHeight: 22
    implicitWidth: content.implicitWidth
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Link
    Accessible.name: text

    // Space works on its own; Enter should too.
    Keys.onReturnPressed: link.click()
    Keys.onEnterPressed: link.click()

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }

    background: Item {
        FocusRing {
            visible: link.visualFocus
            anchors.leftMargin: -6
            anchors.rightMargin: -6
            ringRadius: Theme.radiusSm
        }
    }

    contentItem: Item {
        implicitWidth: content.implicitWidth

        Row {
            id: content
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            opacity: link.down ? 0.7 : 1

            Icon {
                visible: link.iconName.length > 0
                name: link.iconName
                size: 14
                color: link.hovered ? Theme.text : link.tone
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: link.text
                role: "small"
                font.weight: Font.Medium
                font.underline: link.hovered
                color: link.hovered ? Theme.text : link.tone
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: link.trailingIconName.length > 0
                name: link.trailingIconName
                size: 13
                color: link.hovered ? Theme.text : link.tone
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
