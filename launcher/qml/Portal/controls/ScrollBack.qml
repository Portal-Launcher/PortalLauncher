import QtQuick

// Puts a list or a page back where it was scrolled to, in something that was only just built: what it shows comes
// over the next moments, and until there is enough of it the place does not exist yet.
Timer {
    id: back

    required property var view
    property var to: null
    property real set: 0
    property int tries: 0

    // Where the view is now. A list says it by the row at its top, since it only guesses how tall the rows are that
    // it has not made yet.
    function place() {
        if (!view || view.contentY - view.originY <= 1)
            return null
        // The top can lie in the gap over a row.
        let row = -1
        for (let down = 0; view.indexAt !== undefined && row < 0 && down < 200; down += 10)
            row = view.indexAt(view.contentX + 2, view.contentY + down)
        const item = row >= 0 ? view.itemAtIndex(row) : null
        return { y: view.contentY - view.originY, row: item ? row : -1, inset: item ? view.contentY - item.y : 0 }
    }

    function go(place) {
        to = place
        tries = 0
        stop()
        if (!place || !view)
            return
        step()
        start()
    }

    function step() {
        let there = false
        if (to.row >= 0) {
            if (to.row < view.count) {
                // 0 is Beginning, for a list and for a grid.
                view.positionViewAtIndex(to.row, 0)
                const item = view.itemAtIndex(to.row)
                if (item)
                    view.contentY = item.y + to.inset
                there = item !== null
            }
        } else {
            const end = Math.max(0, view.contentHeight - view.height + view.bottomMargin)
            view.contentY = view.originY + Math.min(to.y, end)
            there = to.y <= end
        }
        set = view.contentY
        return there
    }

    interval: 30
    repeat: true
    onTriggered: {
        // Somebody has scrolled since, or it is shorter now than it was.
        if (!view || Math.abs(view.contentY - set) > 1 && view.visible || ++tries > 200 || step() && tries > 8)
            stop()
    }
}
