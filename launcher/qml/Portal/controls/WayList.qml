import QtQuick
import Portal

// A short list of the ways to do one thing ("ways a skin comes in", "other ways to get an
// instance"), one line each in a single panel. Made instead of a row of equal cards with an
// icon, a title and a grey sentence each: a list reads in one look, and a card per choice makes
// three small choices look like three big ones.
//
// ways: [{ key, title, detail, hint }], hint being a key to press ("Ctrl V") or empty.
Rectangle {
    id: list

    property var ways: []
    // The name each row's item gets, followed by the way's key ("way-" makes "way-file").
    property string namePrefix: "way-"

    signal picked(string key)

    implicitHeight: rows.height
    radius: Theme.radiusLg
    color: Theme.surface
    border.width: 1
    border.color: Theme.line

    Column {
        id: rows
        width: parent.width

        Repeater {
            model: list.ways

            Item {
                id: way

                required property var modelData
                required property int index
                readonly property string hint: modelData.hint || ""

                objectName: list.namePrefix + modelData.key
                width: rows.width
                height: Math.max(56, words.implicitHeight + 20)
                activeFocusOnTab: true

                Accessible.role: Accessible.Button
                Accessible.name: modelData.title
                Accessible.description: modelData.detail || ""
                Accessible.onPressAction: list.picked(modelData.key)
                Keys.onReturnPressed: list.picked(modelData.key)
                Keys.onEnterPressed: list.picked(modelData.key)
                Keys.onSpacePressed: list.picked(modelData.key)
                // The arrows walk the rows and stop at either end; Tab leaves the list.
                Keys.onDownPressed: if (index < list.ways.length - 1) nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onUpPressed: if (index > 0) nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

                HoverHandler {
                    id: hover
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    id: tap
                    onTapped: list.picked(way.modelData.key)
                }

                // The row's own wash, inset from the panel's edge so the corners stay the panel's.
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: Theme.radius
                    color: tap.pressed ? Theme.pressed : hover.hovered ? Theme.hover : "transparent"

                    Behavior on color {
                        ColorAnimation { duration: Theme.fast }
                    }

                    FocusRing {
                        visible: way.activeFocus
                        ringRadius: Theme.radius
                    }
                }
                Rectangle {
                    visible: way.index > 0
                    x: 16
                    width: parent.width - 32
                    height: 1
                    color: Theme.line
                }
                Column {
                    id: words
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.right: hintLabel.left
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: way.modelData.title
                        role: "strong"
                    }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        text: way.modelData.detail || ""
                        role: "small"
                        color: Theme.textDim
                        // A narrow window takes a second line rather than a cut one.
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Label {
                    id: hintLabel
                    anchors.right: arrow.left
                    anchors.rightMargin: way.hint.length > 0 ? 10 : 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: way.hint.length > 0 ? implicitWidth : 0
                    text: way.hint
                    role: "meta"
                    color: Theme.textDim
                }
                Icon {
                    id: arrow
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    name: "chevron-right"
                    size: 15
                    color: hover.hovered ? Theme.text : Theme.textDim
                }
            }
        }
    }
}
