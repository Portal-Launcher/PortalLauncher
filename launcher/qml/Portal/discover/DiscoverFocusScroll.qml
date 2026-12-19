import QtQuick
import Portal

// Keeps whatever has keyboard focus inside a scrolling area. Declare one in a
// Flickable, ListView or GridView and point `view` at it. For an area with
// nothing of its own to focus, make the view a tab stop and hand its key events
// to key(), so it can still be read from the keyboard.
QtObject {
    id: follow

    required property Flickable view
    property real margin: 14
    // How far an arrow key moves.
    property real lineStep: 56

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

    function lowest() {
        return view.originY - view.topMargin
    }

    function highest() {
        return Math.max(lowest(), view.originY + view.contentHeight - view.height + view.bottomMargin)
    }

    function scrollTo(y) {
        const to = Math.max(lowest(), Math.min(highest(), y))
        if (Math.abs(to - view.contentY) < 1)
            return
        glide.stop()
        if (Theme.reduceMotion) {
            view.contentY = to
            return
        }
        glide.to = to
        glide.start()
    }

    function reveal(item) {
        if (!item || item === view || !view.visible || view.height <= 0 || !inside(item))
            return
        const r = item.mapToItem(view.contentItem, 0, 0)
        const top = r.y - margin
        const bottom = r.y + item.height + margin
        let to = view.contentY
        if (top < view.contentY)
            to = top
        else if (bottom > view.contentY + view.height)
            to = Math.min(bottom - view.height, top)
        scrollTo(to)
    }

    // Arrows, Page Up and Down, Home, End, and Space like a browser. Keys the
    // view's own children took never get here.
    function key(event) {
        const from = glide.running ? glide.to : view.contentY
        const page = Math.max(lineStep, view.height - lineStep)
        let to = NaN
        if (event.key === Qt.Key_Down)
            to = from + lineStep
        else if (event.key === Qt.Key_Up)
            to = from - lineStep
        else if (event.key === Qt.Key_PageDown || (event.key === Qt.Key_Space && !(event.modifiers & Qt.ShiftModifier)))
            to = from + page
        else if (event.key === Qt.Key_PageUp || event.key === Qt.Key_Space)
            to = from - page
        else if (event.key === Qt.Key_Home)
            to = lowest()
        else if (event.key === Qt.Key_End)
            to = highest()
        if (isNaN(to))
            return
        // A controller's Up and Down at the end of the area go on to what is past it, rather
        // than stopping there.
        const arrow = event.key === Qt.Key_Down || event.key === Qt.Key_Up
        if (arrow && Pad.active && Math.abs(Math.max(lowest(), Math.min(highest(), to)) - from) < 1)
            return
        scrollTo(to)
        event.accepted = true
    }
}
