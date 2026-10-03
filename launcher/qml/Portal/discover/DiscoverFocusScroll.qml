import QtQuick
import Portal

// Keeps whatever has keyboard focus inside a scrolling area. Declare one in a
// Flickable, ListView or GridView and point `view` at it.
QtObject {
    id: follow

    required property Flickable view
    property real margin: 14

    readonly property NumberAnimation glide: NumberAnimation {
        target: follow.view
        property: "contentY"
        duration: Theme.normal
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    readonly property Connections watch: Connections {
        target: follow.view.Window.window
        function onActiveFocusItemChanged() {
            follow.reveal(follow.view.Window.window.activeFocusItem)
        }
    }

    function inside(item) {
        for (let p = item; p; p = p.parent) {
            if (p === view.contentItem)
                return true
        }
        return false
    }

    function reveal(item) {
        if (!item || item === view || !view.visible || view.height <= 0 || !inside(item))
            return
        const r = item.mapToItem(view.contentItem, 0, 0)
        const top = r.y - margin
        const bottom = r.y + item.height + margin
        const low = view.originY - view.topMargin
        const high = Math.max(low, view.originY + view.contentHeight - view.height + view.bottomMargin)
        let to = view.contentY
        if (top < view.contentY)
            to = top
        else if (bottom > view.contentY + view.height)
            to = Math.min(bottom - view.height, top)
        to = Math.max(low, Math.min(high, to))
        if (Math.abs(to - view.contentY) < 1)
            return
        if (Theme.reduceMotion) {
            view.contentY = to
            return
        }
        glide.stop()
        glide.to = to
        glide.start()
    }
}
