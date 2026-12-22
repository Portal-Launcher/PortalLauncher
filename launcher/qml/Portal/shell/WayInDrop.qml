import QtQuick
import Portal
import Portal.Backend

// The window-wide way in: a pack file, a link or a code dropped anywhere, or pasted with
// Ctrl V when nothing that takes text has the keyboard. It sits under the pages, so a page
// that takes drops of its own (mods on Content, worlds on Worlds, skins in the Wardrobe)
// gets them first; what a page turns down falls through to here. WayInVeil draws the state.
DropArea {
    id: drop

    // What is being dragged over the window, read by WayIn: { kind, title, hint, icon, actions }.
    property var seen: ({})
    readonly property bool showing: seen.kind !== undefined && seen.kind.length > 0
    // Scripted runs show the state without a real drag (nothing can drag onto a hidden window).
    property bool staged: false

    function typing() {
        const f = drop.Window.activeFocusItem
        return f !== null && f.cursorPosition !== undefined && f.readOnly !== true
    }

    function stage(urls, text) {
        seen = WayIn.readDrop(urls || [], text || "")
        staged = showing
    }

    function unstage() {
        staged = false
        seen = ({})
    }

    onEntered: drag => {
        // Something of Portal's own on its way out, such as a screenshot.
        if (drag.source) {
            drag.accepted = false
            return
        }
        const found = WayIn.readDrop(drag.hasUrls ? drag.urls : [], drag.hasText ? drag.text : "")
        if (!found.kind || found.kind.length === 0) {
            drag.accepted = false
            return
        }
        drag.accept(Qt.CopyAction)
        seen = found
    }
    onExited: if (!staged) seen = ({})
    onDropped: event => {
        const urls = event.hasUrls ? event.urls : []
        const text = event.hasText ? event.text : ""
        seen = ({})
        if (WayIn.actOnDrop(urls, text))
            event.accept(Qt.CopyAction)
    }

    Shortcut {
        sequences: [StandardKey.Paste]
        enabled: !drop.typing()
        onActivated: WayIn.paste()
    }
}
