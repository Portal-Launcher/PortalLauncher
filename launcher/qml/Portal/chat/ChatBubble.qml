import QtQuick
import Portal
import Portal.Backend
import "../people"

// One message, with the day above it where a new one begins and how far it got under the player's newest.
Item {
    id: row

    required property int index
    required property string messageId
    required property bool mine
    required property string words
    required property string state_
    required property string why
    required property string day
    required property string clock
    required property bool first
    required property bool last
    required property bool big
    required property bool fresh
    required property bool newestMine

    readonly property bool failed: state_ === "failed"
    readonly property bool under: failed || (mine && newestMine) || state_ === "unsure"
    readonly property color ink: mine ? Theme.buttonInk : Theme.text
    readonly property string stateWords: state_ === "sending" ? (Chat.up ? qsTr("Sending") : qsTr("Goes out when you're back online")) : state_ === "sent" ? qsTr("Sent") : state_ === "delivered" ? qsTr("Delivered")
                                        : state_ === "unsure" ? qsTr("It may not have reached them.") : ""

    signal linkRequested(string address)
    signal menuRequested(Item anchor, real x, real y)

    height: column.height
    Accessible.role: Accessible.ListItem
    Accessible.name: [mine ? qsTr("You: %1").arg(words) : qsTr("%1: %2").arg(Chat.peerName).arg(words), clock, failed ? qsTr("Not sent.") + " " + why : under ? stateWords : ""].filter(s => s.length > 0).join(", ")

    Column {
        id: column
        width: parent.width

        Item {
            visible: row.day.length > 0
            width: parent.width
            height: visible ? 38 : 0
            Label {
                anchors.centerIn: parent
                text: row.day
                role: "small"
                color: Theme.textDim
            }
        }
        // Where the player stopped reading.
        Item {
            visible: row.fresh
            width: parent.width
            height: visible ? 28 : 0
            Rectangle {
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 40
                height: 1
                color: Theme.accentLine
            }
            Rectangle {
                anchors.centerIn: parent
                width: newWords.width + 16
                height: newWords.height
                color: Theme.surface
                Label {
                    id: newWords
                    x: 8
                    text: qsTr("New messages")
                    role: "small"
                    color: Theme.accentText
                }
            }
        }
        Item {
            width: 1
            height: row.first && row.day.length === 0 && !row.fresh ? 10 : 2
        }

        Item {
            width: parent.width
            height: plate.height

            // Whose words they are, once beside the last of several in a row.
            PersonFace {
                visible: !row.mine && row.last
                x: 16
                anchors.bottom: plate.bottom
                size: 28
                uuid: row.mine ? "" : Chat.peer
                name: Chat.peerName
            }
            Rectangle {
                id: plate
                // A line of text much longer than this is hard to follow, however wide the window is.
                readonly property real most: Math.min(560, Math.floor((row.width - (row.mine ? 0 : 38)) * 0.8) - 28)
                anchors.right: row.mine ? parent.right : undefined
                anchors.rightMargin: 16
                x: 54
                width: said.width + (row.big ? 0 : 26)
                height: said.height + (row.big ? 4 : 16)
                color: row.big ? "transparent" : row.failed ? Theme.alpha(Theme.danger, 0.14) : row.mine ? Theme.button : Theme.raised
                border.width: row.big || (row.mine && !row.failed) ? 0 : 1
                border.color: row.failed ? Theme.alpha(Theme.danger, 0.5) : Theme.line
                // Several in a row by one person stand as one piece: the corners between them are tighter.
                topLeftRadius: row.mine || row.first ? 14 : 5
                bottomLeftRadius: row.mine || row.last ? 14 : 5
                topRightRadius: !row.mine || row.first ? 14 : 5
                bottomRightRadius: !row.mine || row.last ? 14 : 5
                opacity: row.state_ === "sending" ? 0.7 : 1

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }

                TextEdit {
                    id: said
                    x: row.big ? 0 : 13
                    y: row.big ? 2 : 8
                    width: Math.min(plate.most, Math.ceil(measure.implicitWidth) + 1)
                    // Escaped where it is made: what a friend writes is only ever words, whatever it looks like.
                    text: Chat.rich(row.words, String(row.failed ? Theme.danger : row.mine ? Theme.buttonInk : Theme.accentText))
                    textFormat: TextEdit.RichText
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    persistentSelection: false
                    activeFocusOnTab: false
                    color: row.failed ? Theme.text : row.ink
                    selectionColor: row.mine ? Theme.alpha(Theme.buttonInk, 0.3) : Theme.alpha(Theme.accent, 0.4)
                    selectedTextColor: color
                    font.family: Theme.fontUi
                    font.pixelSize: row.big ? 34 : 14
                    onLinkActivated: link => row.linkRequested(link)
                    Accessible.ignored: true

                    // As wide as its longest line, and no wider than it may be.
                    Text {
                        id: measure
                        visible: false
                        text: row.words
                        textFormat: Text.PlainText
                        font: said.font
                    }
                    HoverHandler {
                        cursorShape: said.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.IBeamCursor
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: point => row.menuRequested(said, point.position.x, point.position.y)
                    }
                }
            }
            // When exactly, beside it and out of the way.
            Label {
                anchors.verticalCenter: plate.verticalCenter
                anchors.right: row.mine ? plate.left : undefined
                anchors.left: row.mine ? undefined : plate.right
                anchors.margins: 8
                text: row.clock
                role: "small"
                tabular: true
                color: Theme.textDim
                opacity: hover.hovered ? 1 : 0
                Behavior on opacity {
                    NumberAnimation { duration: Theme.fast }
                }
            }
        }

        Item {
            visible: row.under
            width: parent.width
            height: visible ? foot.height + 4 : 0

            Column {
                id: foot
                anchors.right: parent.right
                anchors.rightMargin: 18
                y: 3
                width: parent.width - 78
                spacing: 1

                Row {
                    visible: !row.failed
                    anchors.right: parent.right
                    spacing: 4
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: row.state_ === "delivered" ? "check-check" : row.state_ === "sent" ? "check" : row.state_ === "unsure" ? "circle-question-mark" : "clock"
                        size: 12
                        color: row.state_ === "delivered" ? Theme.accentText : Theme.textDim
                    }
                    Label {
                        text: row.stateWords
                        role: "small"
                        color: Theme.textDim
                    }
                }
                Label {
                    visible: row.failed
                    width: parent.width
                    text: qsTr("Not sent.") + (row.why.length > 0 ? " " + row.why : "")
                    role: "small"
                    color: Theme.danger
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    horizontalAlignment: Text.AlignRight
                }
                Label {
                    id: again
                    visible: row.failed
                    objectName: "chatAgain"
                    anchors.right: parent.right
                    text: qsTr("Try again")
                    role: "small"
                    font.underline: true
                    color: Theme.accentText
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: Chat.again(row.messageId)
                    Keys.onReturnPressed: Chat.again(row.messageId)
                    Keys.onSpacePressed: Chat.again(row.messageId)
                    FocusRing { visible: again.activeFocus }
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Chat.again(row.messageId)
                    }
                }
            }
        }
    }
    HoverHandler { id: hover }
}
