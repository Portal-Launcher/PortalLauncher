import QtQuick
import QtQuick.Templates as T
import Portal

// Typing with a controller. A text field pressed with A opens this along the bottom of the
// window: the pad moves between the keys, A types the one it is on, X deletes, Y is a space,
// LB and RB move the caret, LT switches capitals, RT switches to symbols, Start is Enter and B
// puts it away. The field keeps the keyboard focus the whole time and hears the typing as it
// would from a keyboard, so a search runs as the letters arrive. Keys can be clicked too.
T.Popup {
    id: board

    // Set by the shell when the build can type for it (Gamepad.typeText).
    property var pad: null
    property Item target: null
    property bool shifted: false
    property bool symbols: false
    // Which key the controller is on.
    property int row: 1
    property int col: 0
    // The key A just pressed, drawn pressed for a moment as a click would.
    property bool flashing: false
    property Timer unflash: Timer {
        interval: Math.max(90, Theme.fast)
        onTriggered: board.flashing = false
    }

    readonly property bool showing: visible && target !== null
    readonly property var rows: symbols
        ? ["1234567890", "@#$%&*()-+", "!?:;/\\\"'=_", "<>[]{}|~^."]
        : shifted ? ["1234567890", "QWERTYUIOP", "ASDFGHJKL'", "ZXCVBNM,.-"]
                  : ["1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-"]
    // The last row: what is not a letter. Widths in keys.
    readonly property var actions: [
        { key: "shift", icon: "arrow-big-up", span: 1.5, label: qsTr("Capitals") },
        { key: "symbols", text: symbols ? "abc" : "#+=", span: 1.5, label: symbols ? qsTr("Letters") : qsTr("Symbols") },
        { key: "space", icon: "space", span: 3, label: qsTr("Space") },
        { key: "delete", icon: "delete", span: 1.5, label: qsTr("Delete") },
        { key: "done", icon: "corner-down-left", text: qsTr("Done"), span: 2.5, label: qsTr("Done") }
    ]
    readonly property real keySize: 44
    readonly property real gap: 6

    function open(field) {
        target = field
        row = 1
        col = 0
        shifted = false
        symbols = false
        visible = true
    }

    function close() {
        visible = false
        target = null
    }

    function rowCount(r) {
        return r < 4 ? rows[r].length : actions.length
    }

    // Where a key's middle is, in key widths, so moving up or down lands on the key below.
    function middle(r, c) {
        if (r < 4)
            return c + 0.5
        let at = 0
        for (let i = 0; i < c; i++)
            at += actions[i].span
        return at + actions[c].span / 2
    }

    function move(dir) {
        if (dir === "left" || dir === "right") {
            const n = rowCount(row)
            col = (col + (dir === "right" ? 1 : n - 1)) % n
            return
        }
        const to = (row + (dir === "down" ? 1 : 4)) % 5
        const x = middle(row, col)
        let best = 0
        let bestOff = Infinity
        for (let c = 0; c < rowCount(to); c++) {
            const off = Math.abs(middle(to, c) - x)
            if (off < bestOff) {
                bestOff = off
                best = c
            }
        }
        row = to
        col = best
    }

    // The controller's buttons while the keyboard is up. True when one was used.
    function button(name) {
        switch (name) {
        case "a":
            flashing = true
            unflash.restart()
            hit(row < 4 ? rows[row][col] : actions[col].key)
            return true
        case "b": case "back": close(); return true
        case "x": hit("delete"); return true
        case "y": hit("space"); return true
        case "lb": key(Qt.Key_Left); return true
        case "rb": key(Qt.Key_Right); return true
        case "lt": shifted = !shifted; return true
        case "rt": symbols = !symbols; return true
        case "start": hit("done"); return true
        }
        return false
    }

    function key(code) {
        if (target && pad)
            pad.sendKey(target, code, 0, false)
    }

    function type(text) {
        if (!target)
            return
        if (pad) {
            pad.typeText(target, text)
            return
        }
        // Without the backend (an older build) the text goes in directly.
        if (target.selectedText.length > 0)
            target.remove(target.selectionStart, target.selectionEnd)
        target.insert(target.cursorPosition, text)
    }

    function hit(what) {
        if (!target)
            return
        switch (what) {
        case "shift": shifted = !shifted; return
        case "symbols": symbols = !symbols; return
        case "space": type(" "); return
        case "delete":
            if (pad)
                key(Qt.Key_Backspace)
            else if (target.cursorPosition > 0)
                target.remove(target.cursorPosition - 1, target.cursorPosition)
            return
        case "done": {
            const field = target
            close()
            // A field of one line hears Enter, so a search runs; in one of many lines (notes)
            // Enter would start a new line, and Done only puts the keyboard away.
            if (field.acceptableInput === undefined)
                return
            if (pad)
                pad.sendKey(field, Qt.Key_Return, 0, false)
            else if (field.accepted)
                field.accepted()
            return
        }
        }
        type(what)
        // A capital is for one letter, the way a phone does it.
        if (shifted && !symbols)
            shifted = false
    }

    // The field went away or somebody else has the keyboard: so does this.
    Connections {
        target: board.target
        function onActiveFocusChanged() {
            if (board.target && !board.target.activeFocus)
                board.close()
        }
        function onVisibleChanged() {
            if (board.target && !board.target.visible)
                board.close()
        }
    }

    // What it is placed in: the whole window.
    property Item host: null

    parent: host
    focus: false
    modal: false
    closePolicy: T.Popup.NoAutoClose
    x: Math.round((parent ? parent.width : 0) / 2 - width / 2)
    y: Math.round((parent ? parent.height : 0) - height - 24)
    padding: 16
    implicitWidth: contentWidth + leftPadding + rightPadding
    implicitHeight: contentHeight + topPadding + bottomPadding
    transformOrigin: Item.Bottom

    enter: PopupEnter {}
    exit: PopupExit {}

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            color: Theme.shadow
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.surface
            border.width: 1
            border.color: Theme.line
        }
    }

    contentItem: Column {
        id: keys

        readonly property alias keySize: board.keySize
        readonly property alias gap: board.gap
        // What a key reads and calls: in a key, board is the key's own property.
        property alias row: board.row
        property alias col: board.col
        readonly property alias rows: board.rows
        readonly property alias flashing: board.flashing
        readonly property alias shifted: board.shifted
        readonly property alias symbols: board.symbols
        function hit(what) {
            board.hit(what)
        }

        spacing: board.gap

        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("On-screen keyboard")

        // What is in the field, so it can be read even when the keyboard covers the field.
        Rectangle {
            width: board.keySize * 10 + board.gap * 9
            height: 40
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.accentLine

            TextInput {
                id: echo
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                verticalAlignment: TextInput.AlignVCenter
                readOnly: true
                activeFocusOnPress: false
                text: board.target ? board.target.text : ""
                echoMode: board.target && board.target.echoMode !== undefined ? board.target.echoMode : TextInput.Normal
                cursorPosition: board.target ? Math.min(board.target.cursorPosition, text.length) : 0
                cursorVisible: true
                // A still caret: nothing blinks at rest.
                cursorDelegate: Rectangle {
                    width: 2
                    color: Theme.accent
                }
                color: Theme.text
                font.family: Theme.fontUi
                font.pixelSize: 15
                clip: true
            }
            Label {
                visible: echo.text.length === 0
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28
                text: board.target && board.target.placeholderText ? board.target.placeholderText : ""
                color: Theme.textDim
            }
        }

        Repeater {
            model: 4

            Row {
                id: line

                required property int index

                spacing: board.gap

                Repeater {
                    model: board.rows[line.index].length

                    PadKey {
                        required property int index
                        board: keys
                        r: line.index
                        c: index
                        text: board.rows[line.index][index]
                        onHit: board.hit(text)
                    }
                }
            }
        }

        Row {
            spacing: board.gap

            Repeater {
                model: board.actions

                PadKey {
                    required property var modelData
                    required property int index
                    board: keys
                    r: 4
                    c: index
                    width: board.keySize * modelData.span + board.gap * (modelData.span - 1)
                    text: modelData.text || ""
                    iconName: modelData.icon || ""
                    label: modelData.label
                    lit: (modelData.key === "shift" && board.shifted) || (modelData.key === "symbols" && board.symbols)
                    onHit: board.hit(modelData.key)
                }
            }
        }
    }
}
