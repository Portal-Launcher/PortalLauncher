import QtQuick
import Portal

// The few words after a setting's name that say where its value stands, the
// same on every row in Settings and on an instance's Settings tab: "Default
// 4 GB" on a changed global row, "Launcher 4 GB" or "This instance" on an
// instance row. Right after a change it says what happened instead, with an
// Undo, for a few seconds. It sits on the name's line, so nothing below it
// moves when it speaks.
Item {
    id: status

    // What it says at rest.
    property string text: ""
    // At rest in the accent: the value is this instance's own.
    property bool strong: false
    // Mono capitals, like the facts and group names.
    property bool mono: true

    // Kept past its time while the keyboard is on the Undo, until it is pressed or left.
    readonly property bool fresh: (freshTimer.running || undoLink.activeFocus) && freshText.length > 0
    property string freshText: ""
    property var undoAction: null

    // Says what just happened. `undo` is called if the person takes it back.
    function tell(text, undo) {
        freshText = text
        undoAction = undo
        freshTimer.restart()
    }

    function forget() {
        freshTimer.stop()
        freshText = ""
        undoAction = null
    }

    implicitHeight: 18
    implicitWidth: words.implicitWidth + (undoLink.visible ? undoLink.width + 10 : 0)
    visible: fresh || text.length > 0

    Timer {
        id: freshTimer
        interval: 6000
    }

    Label {
        id: words
        width: Math.min(implicitWidth, status.width - (undoLink.visible ? undoLink.width + 10 : 0))
        anchors.verticalCenter: parent.verticalCenter
        text: status.fresh ? status.freshText : status.text
        role: status.mono && !status.fresh ? "meta" : "small"
        color: status.fresh || status.strong ? Theme.accentText : Theme.textDim
        elide: Text.ElideRight
    }
    SettingsLink {
        id: undoLink
        objectName: "rowUndo"
        visible: status.fresh && status.undoAction !== null
        x: words.width + 10
        anchors.verticalCenter: parent.verticalCenter
        implicitHeight: 18
        text: qsTr("Undo")
        onClicked: {
            const action = status.undoAction
            // The link goes away with the words: the keyboard goes on to the row's control.
            const next = activeFocus ? nextItemInFocusChain(true) : null
            status.forget()
            if (action)
                action()
            if (next)
                next.forceActiveFocus(Qt.TabFocusReason)
        }
    }
}
