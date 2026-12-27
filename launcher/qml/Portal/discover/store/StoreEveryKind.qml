import QtQuick
import Portal
import Portal.Backend

// Where the front page ends: every kind of thing there is, for somebody who read all of it and found nothing.
Item {
    id: every

    required property var section
    required property var front

    // Where one line holds all of them, the one at the top of the page has them already.
    readonly property bool needed: field.height > Theme.controlHeightSm + 1

    // How many lines the chips take depends on their words, so the height comes from them.
    function heightFor(w) {
        return needed ? 46 + field.height : 1
    }
    opacity: needed ? 1 : 0
    enabled: needed

    StoreHeading {
        width: parent.width
        title: every.section.title
    }
    Flow {
        id: field
        y: 46
        width: parent.width
        spacing: 8

        Repeater {
            model: Discover.categoriesFor(every.front.type)

            Chip {
                required property var modelData
                readonly property bool storeStop: true

                checkable: false
                quiet: true
                text: modelData.label
                Accessible.role: Accessible.Button
                onClicked: every.front.kindOpened(modelData.key)
            }
        }
    }
}
