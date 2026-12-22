import QtQuick
import Portal

// The band at the head of a pane that says what is true on this PC before any
// row asks you to change it. Facts sit side by side on the page itself, in line
// with the title over them, and wrap when the column is narrow.
Item {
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

    // Whether any value on the band is set large: then the small ones stand on its line.
    readonly property bool large: {
        for (const child of grid.children) {
            if (child.present === true && child.display)
                return true
        }
        return false
    }

    width: parent ? parent.width : 0
    implicitHeight: shownCount > 0 ? grid.height : 0
    height: implicitHeight
    visible: shownCount > 0

    Grid {
        id: grid

        // The widest fact sets how many stand on a line, down to two: a very long value is cut before it takes one alone.
        readonly property real widest: {
            let most = 170
            for (const child of children) {
                if (child.present === true)
                    most = Math.max(most, child.needed)
            }
            return Math.min(most, Math.max(170, (band.width + 28) / 2))
        }
        readonly property int fits: Math.max(1, Math.min(band.shownCount, Math.floor((band.width + 28) / widest)))
        // Four stand two and two rather than three and one alone.
        readonly property int perLine: fits > 2 && band.shownCount % fits === 1 ? fits - 1 : fits
        readonly property real cellWidth: Math.floor((band.width + 28) / perLine)

        width: parent.width
        columns: perLine
        onChildrenChanged: {
            for (const child of children)
                child.width = Qt.binding(() => grid.cellWidth)
        }
    }
}
