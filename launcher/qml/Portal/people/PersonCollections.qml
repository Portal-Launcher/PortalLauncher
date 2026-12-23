import QtQuick
import Portal
import Portal.Backend
import "../discover/store"

// The collections somebody has published, as they stand on Discover. A row of them at first, all of them when asked.
ProfileSection {
    id: part

    property string personId: ""
    property string name: ""
    property bool whole: false
    readonly property var told: personId !== "" && Storefront.collected >= 0 ? Storefront.collectionsOf(personId, name) : ({ items: [] })
    readonly property var all: told.items

    signal opened(var collection)

    onPersonIdChanged: whole = false
    visible: all.length > 0
    title: qsTr("Collections")
    // Worn on the profile or not: this is what it is for.
    badge: told.curator === true ? "guide" : ""
    action: !whole && all.length > grid.columns ? qsTr("Show all") : ""
    onActed: whole = true

    Grid {
        id: grid
        width: parent.width
        columns: width >= 860 ? 3 : width >= 560 ? 2 : 1
        columnSpacing: 14
        rowSpacing: 14

        Repeater {
            model: part.whole ? part.all : part.all.slice(0, grid.columns)

            StoreCollection {
                required property var modelData

                width: Math.floor((grid.width - (grid.columns - 1) * 14) / grid.columns)
                height: 280
                entry: modelData
                named: false
                onOpened: part.opened(modelData)
            }
        }
    }
}
