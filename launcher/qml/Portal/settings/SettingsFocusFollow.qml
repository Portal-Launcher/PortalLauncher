import QtQuick
import Portal

// Put one of these in a dialog body and the control the keyboard is on stays in
// view when the body scrolls. A dialog body only scrolls when the window is too
// short for it, and the dialog itself does not follow focus.
Item {
    id: follow

    visible: false

    // The flickable the dialog keeps its body in: this item sits in the body
    // column, which sits in the flickable's content item.
    function holder() {
        const column = parent
        const content = column ? column.parent : null
        const flick = content ? content.parent : null
        return flick && flick.contentItem === content ? flick : null
    }

    function ensureVisible() {
        const flick = holder()
        const item = Window.activeFocusItem
        if (!flick || !item || flick.contentHeight <= flick.height + 1)
            return
        let inside = false
        for (let p = item; p; p = p.parent) {
            if (p === flick.contentItem) {
                inside = true
                break
            }
        }
        if (!inside)
            return
        const top = item.mapToItem(flick.contentItem, 0, 0).y
        const bottom = top + item.height
        let to = flick.contentY
        if (top < flick.contentY + 8)
            to = top - 16
        else if (bottom > flick.contentY + flick.height - 8)
            to = bottom - flick.height + 16
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, to))
    }

    Connections {
        target: follow.Window.window
        function onActiveFocusItemChanged() {
            Qt.callLater(follow.ensureVisible)
        }
    }
}
