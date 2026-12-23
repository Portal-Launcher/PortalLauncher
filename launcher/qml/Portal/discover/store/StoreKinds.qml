import QtQuick
import Portal
import Portal.Backend

// The kinds of things there are, on one line: the quick way out for somebody who came with
// something in mind. As many as fit; every one of them is under Filters.
Item {
    id: kinds

    required property var section
    required property var front

    function heightFor(w) {
        return Theme.controlHeightSm
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: section.title

    Row {
        id: line
        spacing: 8

        Label {
            height: Theme.controlHeightSm
            rightPadding: 6
            verticalAlignment: Text.AlignVCenter
            text: kinds.section.title
            color: Theme.textMuted
        }
        Repeater {
            model: Discover.categoriesFor(kinds.front.type)

            Chip {
                required property var modelData
                readonly property bool storeStop: true

                visible: x + width <= kinds.width
                checkable: false
                quiet: true
                text: modelData.label
                Accessible.role: Accessible.Button
                onClicked: kinds.front.kindOpened(modelData.key)
            }
        }
    }
}
