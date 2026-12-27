import QtQuick
import Portal
import Portal.Backend

// Saved outfits, one or two to a row.
Item {
    id: shelf

    property var outfits: []
    property string applyingId: ""   // the outfit a wear request is for
    property string menuOutfitId: ""
    // What the stage shows: the outfit that is exactly this is the picked one.
    property string skinId: ""
    property bool slim: false
    property string capeId: ""

    signal picked(var outfit)
    signal wearRequested(var outfit)
    signal menuRequested(var outfit, Item item, real x, real y)

    readonly property int bleed: 16
    readonly property int gap: 12
    readonly property int columns: width >= 500 ? 2 : 1
    readonly property int cardHeight: 124
    readonly property real cardWidth: Math.floor((width - (columns - 1) * gap) / columns)
    readonly property var rows: {
        const out = []
        for (let i = 0; i < outfits.length; i += columns)
            out.push(outfits.slice(i, i + columns))
        return out
    }

    function instanceNames(outfit) {
        const names = []
        for (const id of outfit.instanceIds) {
            const instance = Library.byId(id)
            if (instance)
                names.push(instance.name)
        }
        return names
    }

    ListView {
        id: list
        objectName: "outfitList"
        x: -shelf.bleed
        width: shelf.width + shelf.bleed * 2
        height: shelf.height
        clip: true
        topMargin: 8
        bottomMargin: 28
        model: shelf.rows
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        // The cards take the keyboard themselves; the arrows go from card to card, not to the list.
        keyNavigationEnabled: false

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Outfits")

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: rowItem

            required property var modelData

            width: list.width
            height: shelf.cardHeight + shelf.gap

            Row {
                x: shelf.bleed
                spacing: shelf.gap

                Repeater {
                    model: shelf.columns

                    OutfitCard {
                        id: cardItem

                        required property int index
                        readonly property var cape: outfit && outfit.capeId !== "" ? Wardrobe.capeById(outfit.capeId) : null

                        objectName: outfit ? "outfit-" + outfit.outfitId : ""
                        width: shelf.cardWidth
                        height: shelf.cardHeight
                        outfit: rowItem.modelData[index] ?? null
                        skin: outfit ? Wardrobe.skinById(outfit.skinId) : null
                        capeFile: cape ? cape.file : ""
                        capeName: cape ? cape.name : ""
                        instanceNames: outfit ? shelf.instanceNames(outfit) : []
                        wearing: outfit !== null && !Wardrobe.loading && Wardrobe.currentOutfitId === outfit.outfitId
                        applying: outfit !== null && Wardrobe.applying && shelf.applyingId === outfit.outfitId
                        menuOpen: outfit !== null && shelf.menuOutfitId === outfit.outfitId
                        selected: outfit !== null && shelf.skinId === outfit.skinId && shelf.slim === outfit.slim && shelf.capeId === outfit.capeId
                        onPicked: shelf.picked(outfit)
                        onWearRequested: shelf.wearRequested(outfit)
                        onMenuRequested: (x, y) => shelf.menuRequested(outfit, cardItem, x, y)
                    }
                }
            }
        }
    }
}
