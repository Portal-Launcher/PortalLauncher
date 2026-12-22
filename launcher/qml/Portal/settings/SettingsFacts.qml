import QtQuick
import Portal

// The band at the head of a pane that says what is true on this PC before any
// row asks you to change it. Facts sit side by side on a ground one step below
// the page, and wrap two to a line when the column is narrow.
Rectangle {
    id: band

    default property alias facts: grid.data
    readonly property int shownCount: {
        let n = 0
        for (const child of grid.children) {
            if (child.present === true)
                n++
        }
        return n
    }

    width: parent ? parent.width : 0
    implicitHeight: shownCount > 0 ? grid.height : 0
    height: implicitHeight
    visible: shownCount > 0
    radius: Theme.radius
    color: Theme.sunken

    Grid {
        id: grid

        readonly property int perLine: Math.max(1, Math.min(band.shownCount, Math.floor(band.width / 150)))
        readonly property real cellWidth: Math.floor(band.width / perLine)

        width: parent.width
        columns: perLine
        onChildrenChanged: {
            for (const child of children)
                child.width = Qt.binding(() => grid.cellWidth)
        }
    }
}
