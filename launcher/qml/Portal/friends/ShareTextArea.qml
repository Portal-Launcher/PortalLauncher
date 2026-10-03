import QtQuick
import QtQuick.Templates as T
import Portal

// A few lines of text, styled like TextField. Used for the changelog.
T.TextArea {
    id: area

    implicitWidth: 240
    implicitHeight: Math.max(64, contentHeight + topPadding + bottomPadding)
    leftPadding: 11
    rightPadding: 11
    topPadding: 9
    bottomPadding: 9
    color: enabled ? Theme.text : Theme.textDisabled
    selectionColor: Theme.alpha(Theme.accent, 0.4)
    selectedTextColor: Theme.text
    placeholderTextColor: Theme.textDim
    font.family: Theme.fontUi
    font.pixelSize: 13
    wrapMode: TextEdit.Wrap
    selectByMouse: true
    hoverEnabled: true
    // Tab moves on to the next control instead of typing a tab.
    Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
    Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)

    Accessible.role: Accessible.EditableText
    Accessible.name: placeholderText

    background: Rectangle {
        radius: Theme.radius
        color: area.activeFocus ? Theme.surface : area.hovered ? Theme.hover : Theme.raised
        border.width: 1
        border.color: area.activeFocus ? Theme.accentLine : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }
    }

    Label {
        visible: area.text.length === 0 && area.preeditText.length === 0
        x: area.leftPadding
        y: area.topPadding
        width: area.width - area.leftPadding - area.rightPadding
        text: area.placeholderText
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }
}
