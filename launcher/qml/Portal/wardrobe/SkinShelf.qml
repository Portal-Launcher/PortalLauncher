import QtQuick
import Portal
import Portal.Backend

// The saved skins as a grid of cards. Built from rows so it stays quick with
// hundreds of skins: only the rows on screen exist.
Item {
    id: shelf

    property var skins: []            // what to show, already filtered
    property string selectedId: ""
    property string menuSkinId: ""    // the card whose menu is open
    property bool keyNav: false       // the selection is being moved with the keyboard
    property bool pointerFocus: false
    property var marked: ({})         // skinId: true for every card picked for a shared action
    readonly property int markedCount: Object.keys(marked).length

    signal picked(var skin, int modifiers)
    signal favoriteToggled(var skin)
    signal deleteMarkedRequested()
    signal wearRequested(var skin)
    signal menuRequested(var skin, Item item, real x, real y)
    signal renameRequested(var skin)
    signal deleteRequested(var skin)

    readonly property int bleed: 16   // room around the cards for their lift and shadow
    readonly property int gap: 12
    readonly property int minCard: 128
    readonly property int columns: Math.max(1, Math.floor((width + gap) / (minCard + gap)))
    readonly property real cardWidth: Math.floor((width - (columns - 1) * gap) / columns)
    readonly property real cardHeight: Math.round(cardWidth * 1.26) + 50
    readonly property var rows: {
        const out = []
        for (let i = 0; i < skins.length; i += columns)
            out.push(skins.slice(i, i + columns))
        return out
    }
    readonly property alias list: list

    // While cards are marked the keyboard walks the grid without picking: Enter marks or unmarks
    // the card it is on, as a click does then. This is that card.
    property string cursorId: ""
    onMarkedCountChanged: if (markedCount === 0) cursorId = ""
    // The card the keyboard is on.
    readonly property string keyId: markedCount > 0 && cursorId !== "" && skins.some(s => s.skinId === cursorId) ? cursorId : selectedId

    function indexOf(skinId) {
        for (let i = 0; i < skins.length; i++) {
            if (skins[i].skinId === skinId)
                return i
        }
        return -1
    }
    function indexOfSelected() {
        if (markedCount > 0) {
            const at = indexOf(cursorId)
            if (at >= 0)
                return at
        }
        return indexOf(selectedId)
    }

    // At the edge of the grid a controller's arrow is not used here, so it moves on to what is
    // beside the grid: the stage to the left, the shelf's bar above. The keyboard keeps reading order.
    function leaves(key) {
        if (!Pad.active)
            return false
        const at = indexOfSelected()
        if (at < 0)
            return false
        const column = at % columns
        if (key === Qt.Key_Left)
            return column === 0
        if (key === Qt.Key_Right)
            return column === columns - 1 || at === skins.length - 1
        if (key === Qt.Key_Up)
            return at < columns
        if (key === Qt.Key_Down)
            return Math.floor(at / columns) === Math.floor((skins.length - 1) / columns)
        return false
    }

    function reveal(skinId) {
        for (let i = 0; i < skins.length; i++) {
            if (skins[i].skinId === skinId) {
                list.positionViewAtIndex(Math.floor(i / columns), ListView.Contain)
                return
            }
        }
    }

    // Hands the keyboard to the grid without drawing the focus ring.
    function focusQuietly() {
        pointerFocus = true
        list.forceActiveFocus()
        pointerFocus = false
        keyNav = false
    }

    // Arrow keys walk the grid in reading order.
    function moveSelection(delta) {
        if (skins.length === 0)
            return
        const at = indexOfSelected()
        const next = at < 0 ? 0 : Math.max(0, Math.min(skins.length - 1, at + delta))
        if (markedCount > 0)
            cursorId = skins[next].skinId
        else
            picked(skins[next], 0)
        list.positionViewAtIndex(Math.floor(next / columns), ListView.Contain)
    }

    ListView {
        id: list
        objectName: "skinList"
        x: -shelf.bleed
        width: shelf.width + shelf.bleed * 2
        height: shelf.height
        clip: true
        topMargin: 8
        bottomMargin: 28
        model: shelf.rows
        reuseItems: true
        cacheBuffer: 400
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        focus: true
        // The arrows walk the cards in Keys.onPressed below; the list's own would move a current row
        // nobody sees, and take the arrow a controller needs to leave the grid.
        keyNavigationEnabled: false

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Saved skins")

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        // The focus ring is for the keyboard. A click moves focus here too, quietly.
        onActiveFocusChanged: {
            if (activeFocus && !shelf.pointerFocus) {
                shelf.keyNav = true
                // A controller arriving on the grid lands on a card it can see: the picked one, else the first.
                if (Pad.active) {
                    if (shelf.indexOfSelected() < 0)
                        shelf.moveSelection(0)
                    else
                        shelf.reveal(shelf.keyId)
                }
            }
        }

        Keys.onPressed: event => {
            shelf.keyNav = true
            const at = shelf.indexOfSelected()
            const here = at >= 0 ? shelf.skins[at] : null
            if (shelf.leaves(event.key))
                return
            // On a card's star or menu button, the arrows take the keyboard back to the grid and on from there.
            const arrow = event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down
            if (list.Window.activeFocusItem !== list) {
                if (!arrow && event.key !== Qt.Key_Menu)
                    return
                list.forceActiveFocus()
            }
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && here && shelf.markedCount > 0) {
                if (!event.isAutoRepeat)
                    shelf.picked(here, 0)
            } else if (event.key === Qt.Key_Right) {
                shelf.moveSelection(1)
            } else if (event.key === Qt.Key_Left) {
                shelf.moveSelection(-1)
            } else if (event.key === Qt.Key_Down) {
                shelf.moveSelection(shelf.columns)
            } else if (event.key === Qt.Key_Up) {
                shelf.moveSelection(-shelf.columns)
            } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) && here) {
                shelf.wearRequested(here)
            } else if (event.key === Qt.Key_F2 && here) {
                shelf.renameRequested(here)
            } else if (event.key === Qt.Key_Delete && shelf.markedCount > 0) {
                shelf.deleteMarkedRequested()
            } else if (event.key === Qt.Key_Delete && here) {
                shelf.deleteRequested(here)
            } else if (event.key === Qt.Key_Menu && here) {
                shelf.menuRequested(here, list, shelf.bleed + 20, 60)
            } else {
                return
            }
            event.accepted = true
        }

        delegate: Item {
            id: rowItem

            required property var modelData
            required property int index

            width: list.width
            height: shelf.cardHeight + shelf.gap

            Row {
                x: shelf.bleed
                spacing: shelf.gap

                Repeater {
                    model: shelf.columns

                    SkinCard {
                        id: cardItem

                        required property int index
                        readonly property var cape: skin && skin.capeId !== "" ? Wardrobe.capeById(skin.capeId) : null

                        objectName: skin ? "card-" + skin.skinId : ""
                        width: shelf.cardWidth
                        height: shelf.cardHeight
                        skin: rowItem.modelData[index] ?? null
                        capeFile: cape ? cape.file : ""
                        capeName: cape ? cape.name : ""
                        selected: skin !== null && shelf.selectedId === skin.skinId && shelf.markedCount === 0
                        marked: skin !== null && shelf.marked[skin.skinId] === true
                        marking: shelf.markedCount > 0
                        onFavoriteToggled: shelf.favoriteToggled(skin)
                        wearing: skin !== null && !Wardrobe.loading && Wardrobe.current.skinId === skin.skinId
                        menuOpen: skin !== null && shelf.menuSkinId === skin.skinId
                        keyboardFocus: list.activeFocus && shelf.keyNav && skin !== null && skin.skinId === shelf.keyId
                        onPicked: modifiers => {
                            shelf.focusQuietly()
                            shelf.picked(skin, modifiers)
                        }
                        onWearRequested: shelf.wearRequested(skin)
                        onMenuRequested: (x, y) => shelf.menuRequested(skin, cardItem, x, y)
                    }
                }
            }
        }
    }
}
