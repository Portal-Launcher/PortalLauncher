import QtQuick
import Portal

// Two jobs for a scrolling area: it never comes to rest with a row cut off, and
// whatever takes keyboard focus is scrolled into view. Rows are `rowHeight`
// tall from the top of the content, or are listed in `rows` as [top, bottom]
// pairs when they differ. fit() gives the tallest viewport that ends between
// rows, for the code that sizes the area.
QtObject {
    id: guard

    required property Flickable flickable
    property real rowHeight: 0
    property var rows: []
    property bool snapRest: true
    property bool followFocus: true
    // The SmoothWheel of this area, so a glide is not fought.
    property var wheel: null
    // Room kept around a focused control that is not a whole row.
    property real margin: 8

    property bool settling: false

    // The scroll range. A ListView starts at its header, which the content
    // origin does not include.
    readonly property var area: flickable
    readonly property real headed: area.headerItem ? area.headerItem.height : 0

    function lowest() {
        return flickable.originY - flickable.topMargin - headed
    }

    function highest() {
        const f = flickable
        return Math.max(lowest(), f.originY - headed + f.contentHeight + f.bottomMargin - f.height)
    }

    // True when a viewport edge at y cuts no row.
    function clear(y) {
        const f = flickable
        const top = f.originY
        if (y <= lowest() + 0.5 || y >= top + f.contentHeight - 0.5)
            return true
        if (rowHeight > 0) {
            const r = (y - top) % rowHeight
            return r < 0.5 || rowHeight - r < 0.5
        }
        for (const r of rows) {
            if (y > r[0] + 0.5 && y < r[1] - 0.5)
                return false
        }
        return true
    }

    // The tallest viewport, at most `room`, that shows whole rows from the top.
    // Never less than one row.
    function fit(room) {
        const total = flickable.contentHeight
        if (total <= room)
            return total
        if (rowHeight > 0)
            return Math.max(rowHeight, Math.floor(room / rowHeight) * rowHeight)
        let y = room
        for (const r of rows) {
            if (y > r[0] + 0.5 && y < r[1] - 0.5) {
                y = r[0]
                break
            }
        }
        return Math.min(total, Math.max(y, rows.length > 0 ? rows[0][1] : y))
    }

    function tops(low, max) {
        const out = [low, max]
        if (rowHeight > 0) {
            for (let y = flickable.originY; y < max; y += rowHeight)
                out.push(y)
        } else {
            for (const r of rows) {
                out.push(r[0])
                out.push(r[1])
            }
        }
        return out
    }

    // The scroll position nearest to y that cuts no row at either edge. When
    // an item must stay in view (keepTop to keepBottom) only positions that
    // show it count.
    function nearest(y, keepTop, keepBottom) {
        const f = flickable
        const h = f.height
        const low = lowest()
        const max = highest()
        const wants = !isNaN(keepTop)
        let best = NaN
        let bestBoth = NaN
        for (const c of tops(low, max)) {
            if (c < low - 0.5 || c > max + 0.5)
                continue
            if (wants && (c > keepTop + 0.5 || c + h < keepBottom - 0.5))
                continue
            if (!clear(c))
                continue
            const d = Math.abs(c - y)
            if (isNaN(best) || d < Math.abs(best - y))
                best = c
            if (clear(c + h) && (isNaN(bestBoth) || d < Math.abs(bestBoth - y)))
                bestBoth = c
        }
        return !isNaN(bestBoth) ? bestBoth : !isNaN(best) ? best : Math.max(low, Math.min(max, y))
    }

    function go(y) {
        if (wheel)
            wheel.glide.stop()
        move.stop()
        if (Math.abs(y - flickable.contentY) < 0.5)
            return
        move.to = y
        move.from = flickable.contentY
        move.start()
    }

    // The nearest stop at least distance further on, in either direction,
    // that cuts no row. Prefers one that is clear at the bottom edge too.
    function stepBy(distance) {
        const f = flickable
        const low = lowest()
        const max = highest()
        const from = move.running ? move.to : f.contentY
        const want = from + distance
        const down = distance > 0
        let top = down ? max : low
        let both = NaN
        for (const c of tops(low, max)) {
            if (c < low - 0.5 || c > max + 0.5 || !clear(c))
                continue
            if (down ? c < want - 0.5 : c > want + 0.5)
                continue
            if (down ? c < top : c > top)
                top = c
            if (clear(c + f.height) && (isNaN(both) || (down ? c < both : c > both)))
                both = c
        }
        go(isNaN(both) ? top : both)
    }

    // Arrows, Page Up and Down, Home and End for an area whose rows take no
    // focus of their own. It only moves to places that cut no row.
    function key(event) {
        const page = Math.max(68, flickable.height - 40)
        // Up at the top and Down at the bottom are left alone, so they take the keyboard
        // on to what is above or below the area instead of holding it here.
        const at = move.running ? move.to : flickable.contentY
        if ((event.key === Qt.Key_Down && at >= highest() - 0.5) || (event.key === Qt.Key_Up && at <= lowest() + 0.5))
            return
        if (event.key === Qt.Key_Down)
            stepBy(68)
        else if (event.key === Qt.Key_Up)
            stepBy(-68)
        else if (event.key === Qt.Key_PageDown)
            stepBy(page)
        else if (event.key === Qt.Key_PageUp)
            stepBy(-page)
        else if (event.key === Qt.Key_Home)
            go(lowest())
        else if (event.key === Qt.Key_End)
            go(highest())
        else
            return
        event.accepted = true
    }

    function rest() {
        if (!snapRest || settling || flickable.height <= 0)
            return
        if (flickable.moving || flickable.dragging || (wheel && wheel.gliding)) {
            idle.restart()
            return
        }
        go(nearest(flickable.contentY, NaN, NaN))
    }

    function reveal() {
        if (!followFocus)
            return
        const win = flickable.Window.window
        const item = win ? win.activeFocusItem : null
        if (!item || item === flickable || !item.visible || item.height <= 0)
            return
        let p = item
        while (p && p !== flickable.contentItem)
            p = p.parent
        if (!p)
            return
        const f = flickable
        const at = item.mapToItem(f.contentItem, 0, 0)
        const top = at.y
        const bottom = at.y + item.height
        let y = f.contentY
        if (top - margin < y)
            y = top - margin
        else if (bottom + margin > y + f.height)
            y = bottom + margin - f.height
        else
            return
        y = Math.max(lowest(), Math.min(highest(), y))
        go(snapRest ? nearest(y, top, bottom) : y)
    }

    readonly property Timer idle: Timer {
        interval: 140
        onTriggered: guard.rest()
    }

    readonly property NumberAnimation move: NumberAnimation {
        target: guard.flickable
        property: "contentY"
        duration: Theme.normal
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
        onRunningChanged: guard.settling = running
    }

    readonly property Connections moved: Connections {
        target: guard.flickable
        function onContentYChanged() {
            if (guard.snapRest && !guard.settling)
                idle.restart()
        }
    }

    readonly property Connections focused: Connections {
        target: guard.flickable.Window.window
        function onActiveFocusItemChanged() {
            guard.reveal()
        }
    }

    readonly property Connections gliding: Connections {
        target: guard.wheel
        function onGlidingChanged() {
            if (guard.wheel.gliding)
                guard.move.stop()
        }
    }
}
