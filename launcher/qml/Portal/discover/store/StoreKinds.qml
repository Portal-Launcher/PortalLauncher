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

    // What people look for first stands first; the rest follow in their own order.
    readonly property var known: ({
        mod: ["adventure", "worldgen", "mobs", "technology", "magic", "decoration", "equipment", "storage", "optimization", "food"],
        shader: ["vanilla-like", "realistic", "semi-realistic", "fantasy", "cartoon", "low", "medium", "high"],
        resourcepack: ["16x", "32x", "64x", "vanilla-like", "realistic", "simplistic", "themed", "gui"]
    })
    function ordered(type) {
        const all = Discover.categoriesFor(type)
        const first = (known[type] || []).map(key => all.find(c => c.key === key)).filter(c => c !== undefined)
        return first.concat(all.filter(c => first.indexOf(c) < 0))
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
            model: kinds.ordered(kinds.front.type)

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
