import QtQuick
import Portal

// Keeps keyboard focus in view inside a Flickable. When Tab (or an arrow key)
// puts focus on something above or below the visible part, the view moves
// just far enough to show it, with a little air around it for the focus ring.
Item {
    id: follow

    property Flickable view
    property real margin: 14

    visible: false
    width: 0
    height: 0

    // A list inside the view scrolls its own rows; the outer view only has to
    // show the list.
    function toShow(item) {
        let p = item
        let found = null
        while (p && p !== view.contentItem) {
            if (!found && p !== view && p.contentItem !== undefined && p.contentY !== undefined && p.contentItem !== item)
                found = p
            p = p.parent
        }
        return p ? (found || item) : null
    }

    function reveal(focused) {
        const f = view
        if (!f || !focused || !f.visible)
            return
        const item = toShow(focused)
        if (!item)
            return
        const top = item.mapToItem(f.contentItem, 0, 0).y
        const bottom = top + item.height
        const least = f.originY - f.topMargin
        const most = Math.max(least, f.originY + f.contentHeight - f.height + f.bottomMargin)
        let to = f.contentY
        if (item.height + 2 * margin >= f.height || top - margin < f.contentY)
            to = top - margin
        else if (bottom + margin > f.contentY + f.height)
            to = bottom + margin - f.height
        to = Math.max(least, Math.min(most, to))
        if (Math.abs(to - f.contentY) < 1)
            return
        slide.stop()
        slide.from = f.contentY
        slide.to = to
        slide.restart()
    }

    Connections {
        target: follow.view ? follow.view.Window.window : null

        function onActiveFocusItemChanged() {
            follow.reveal(follow.view.Window.window.activeFocusItem)
        }
    }

    NumberAnimation {
        id: slide
        target: follow.view
        property: "contentY"
        duration: Theme.normal
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
}
