import QtQuick
import Portal

// One fact about the instance in the overview's side panel: what it is, what it is now, and the
// control that changes it when there is one. A row that `opens` is a way into a tab: the whole row
// takes the click and says so with an arrow, the way the lists of ways elsewhere do.
Item {
    id: fact

    property string label
    property string value
    property string detail
    property bool first: false
    property bool opens: false
    property real labelWidth: 112
    // What the label needs to stand on one line; the list gives every row the widest of these.
    readonly property real labelNeeds: Math.ceil(labelText.implicitWidth) + 14
    // A switch or a small button on the right, beside the value.
    property alias trailing: trailingRow.data
    // Buttons that belong to the fact go under its value.
    default property alias extra: words.data

    signal open()

    implicitHeight: Math.max(46, words.implicitHeight + 24, labelText.height + 28)
    activeFocusOnTab: opens

    Accessible.role: opens ? Accessible.Button : Accessible.StaticText
    Accessible.name: label + ": " + value
    Accessible.description: detail
    Accessible.onPressAction: if (fact.opens) fact.open()
    Keys.onReturnPressed: if (fact.opens) fact.open()
    Keys.onEnterPressed: if (fact.opens) fact.open()
    Keys.onSpacePressed: if (fact.opens) fact.open()

    HoverHandler {
        id: hover
        enabled: fact.opens
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        id: tap
        enabled: fact.opens
        onTapped: fact.open()
    }

    // The wash reaches a little past the words, so the row reads as one thing to press.
    Rectangle {
        visible: fact.opens
        anchors.fill: parent
        anchors.leftMargin: -8
        anchors.rightMargin: -8
        anchors.topMargin: 3
        anchors.bottomMargin: 3
        radius: Theme.radius
        color: tap.pressed ? Theme.pressed : hover.hovered ? Theme.hover : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        FocusRing {
            visible: fact.activeFocus
            ringRadius: Theme.radius
        }
    }
    Rectangle {
        visible: !fact.first
        width: parent.width
        height: 1
        color: Theme.line
    }

    Label {
        id: labelText
        y: 14
        width: fact.labelWidth - 12
        text: fact.label
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        maximumLineCount: 2
    }
    Column {
        id: words
        x: fact.labelWidth
        y: 12
        width: parent.width - x - (trailingRow.implicitWidth > 0 ? trailingRow.implicitWidth + 12 : 0) - (fact.opens ? 22 : 0)
        spacing: 2

        Label {
            width: parent.width
            text: fact.value
            wrapMode: Text.WordWrap
            maximumLineCount: 3
        }
        Label {
            visible: text.length > 0
            width: parent.width
            text: fact.detail
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            lineHeight: 1.2
        }
    }
    Row {
        id: trailingRow
        anchors.right: parent.right
        y: 10
        spacing: 4
    }
    Icon {
        visible: fact.opens
        anchors.right: parent.right
        y: 14
        name: "chevron-right"
        size: 15
        color: hover.hovered ? Theme.text : Theme.textDim
    }
}
