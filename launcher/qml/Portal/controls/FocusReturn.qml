import QtQuick

// Gives the keyboard back to where it was when a popup opened, once the popup has
// closed. Qt hands it to the window itself instead, and from there Tab starts again
// at the top of the window. Something that took the keyboard while the popup was
// up (a dialog one of its items opened) keeps it.
//
//   readonly property FocusReturn keeper: FocusReturn { popup: menu }
//   onAboutToShow: keeper.take()
//   onClosed: keeper.give()
QtObject {
    id: keeper

    required property var popup
    property Item saved: null

    function windowOf(item) {
        return item ? item.Window.window : null
    }

    function take() {
        const w = windowOf(popup.parent)
        const item = w ? w.activeFocusItem : null
        // Opened from inside another popup (a submenu): that one gives the keyboard back itself.
        saved = item !== null && !inside(item) ? item : null
    }

    function inside(item) {
        const root = popup.contentItem ? popup.contentItem.parent : null
        for (let p = item; p; p = p.parent) {
            if (p === root)
                return true
        }
        return false
    }

    function give() {
        const item = saved
        saved = null
        if (!item || !item.visible || !item.enabled)
            return
        const w = windowOf(item)
        const now = w ? w.activeFocusItem : null
        if (now !== null && now !== w.contentItem && !inside(now))
            return
        item.forceActiveFocus(Qt.PopupFocusReason)
    }
}
