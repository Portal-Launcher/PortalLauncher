import QtQuick
import QtQuick.Templates as T
import Portal
import "PeopleLinks.js" as PeopleLinks

// The description on your profile, written where it stands. How long it may be is said once it is written in.
Item {
    id: field

    property string value
    signal written(string text)

    readonly property int letters: PeopleLinks.letters(value.trim()).length
    readonly property int lines: value.split("\n").filter(line => line.trim().length > 0).length
    readonly property bool tooLong: lines > 4 || letters > 300

    implicitHeight: area.height
    function take() {
        area.forceActiveFocus(Qt.TabFocusReason)
    }

    T.TextArea {
        id: area
        objectName: "editWords"
        width: parent.width
        height: Math.max(62, contentHeight + topPadding + bottomPadding)
        leftPadding: 10
        rightPadding: 10
        topPadding: 7
        // Room for the count, so the words never run into it.
        bottomPadding: 25
        color: enabled ? Theme.onArt : Theme.onArtDim
        selectionColor: Theme.alpha(Theme.accent, 0.6)
        selectedTextColor: Theme.onArt
        font.family: Theme.fontUi
        font.pixelSize: 15
        wrapMode: TextEdit.Wrap
        textFormat: TextEdit.PlainText
        selectByMouse: true
        hoverEnabled: true
        placeholderText: qsTr("Add a description")
        placeholderTextColor: Theme.onArtMuted
        Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
        Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Description")

        // Reached with the keyboard, one goes on writing at the end.
        onActiveFocusChanged: if (activeFocus && (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason)) cursorPosition = length
        Component.onCompleted: text = field.value
        readonly property string outside: field.value
        onOutsideChanged: if (outside !== text) text = outside
        onTextChanged: {
            // Too long is said and not cut off; only a whole book is.
            const kept = text.slice(0, 2000)
            if (kept !== text) {
                const at = cursorPosition
                text = kept
                cursorPosition = Math.min(at, kept.length)
                return
            }
            field.written(kept)
        }

        background: Rectangle {
            radius: Theme.radius
            color: Theme.alpha(Theme.obsidian, area.activeFocus ? 0.78 : area.hovered ? 0.68 : 0.58)
            border.width: 1
            border.color: area.activeFocus ? Theme.accent : area.hovered ? Theme.onArtLineStrong : Theme.onArtLine
            Behavior on color { ColorAnimation { duration: Theme.fast } }
        }
        Label {
            visible: area.text.length === 0 && area.preeditText.length === 0
            x: area.leftPadding
            y: area.topPadding
            width: area.width - 20
            text: area.placeholderText
            font.pixelSize: 15
            color: Theme.onArtMuted
            Accessible.ignored: true
        }
        Label {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 6
            // Said when it matters: while writing, and when it is too long.
            visible: area.activeFocus || field.tooLong
            text: field.lines > 4 ? qsTr("%1 of 4 lines").arg(field.lines) : qsTr("%1 of 300").arg(field.letters)
            role: "small"
            tabular: true
            color: field.tooLong ? "#ff9d9d" : Theme.onArtMuted
        }
    }
}
