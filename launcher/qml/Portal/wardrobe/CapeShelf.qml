import QtQuick
import Portal
import Portal.Backend
import "../people/Capes.js" as Capes

// Every cape the account has, on the back of the skin from the stage. Pressing one puts it on that skin.
Item {
    id: shelf

    property var capes: []             // { capeId, name, file, texture, worn }, the one on the account first
    property string capeId: ""         // the one picked for the skin on the stage
    property url skinFile
    property bool slim: false
    property bool keyNav: false

    signal picked(string capeId)
    signal signInRequested()

    readonly property int bleed: 16
    readonly property int gap: 12
    readonly property int columns: width >= 500 ? 2 : 1
    readonly property int cardWidth: Math.floor((width - (columns - 1) * gap) / columns)
    readonly property int cardHeight: 136
    readonly property alias list: grid
    // A search earns its place once the capes no longer fit in a glance.
    readonly property bool many: capes.length > 11
    readonly property var none: ({ capeId: "", name: qsTr("No cape"), file: "", texture: "", worn: false })
    readonly property var found: {
        const words = many ? filter.text.trim() : ""
        return words.length === 0 ? [none].concat(capes) : capes.filter(c => Wardrobe.capeMatches(c.name, words))
    }

    // The one in use is on screen when the shelf opens.
    function reveal() {
        const at = found.findIndex(c => c.capeId === capeId)
        grid.currentIndex = Math.max(0, at)
        grid.positionViewAtIndex(grid.currentIndex, GridView.Contain)
    }
    onVisibleChanged: if (visible) Qt.callLater(reveal)

    SearchField {
        id: filter
        objectName: "capeSearch"
        y: 8
        width: parent.width
        visible: shelf.many
        placeholderText: qsTr("Filter capes")
        onTextChanged: grid.currentIndex = 0
        Keys.onDownPressed: grid.forceActiveFocus()
        Keys.onReturnPressed: {
            if (shelf.found.length > 0)
                shelf.picked(shelf.found[Math.max(0, grid.currentIndex)].capeId)
        }
    }

    GridView {
        id: grid
        objectName: "capeGrid"
        x: -shelf.bleed
        y: filter.visible ? filter.y + filter.height + 4 : 0
        width: shelf.width + shelf.bleed * 2
        height: parent.height - y
        visible: count > 0 && shelf.capes.length > 0
        clip: true
        leftMargin: shelf.bleed
        rightMargin: 0
        topMargin: 8
        bottomMargin: 28
        cellWidth: shelf.cardWidth + shelf.gap
        cellHeight: shelf.cardHeight + shelf.gap
        model: shelf.found
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        highlightFollowsCurrentItem: false

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Capes")

        SmoothWheel {
            flickable: grid
        }
        ScrollBar.vertical: ScrollBar {}

        onActiveFocusChanged: if (!activeFocus) shelf.keyNav = false
        onCurrentIndexChanged: if (activeFocus) positionViewAtIndex(currentIndex, GridView.Contain)
        onCurrentItemChanged: if (activeFocus && currentItem) Accessible.announce(currentItem.Accessible.name + ". " + currentItem.Accessible.description)

        function take() {
            if (currentIndex >= 0 && currentIndex < shelf.found.length)
                shelf.picked(shelf.found[currentIndex].capeId)
        }
        Keys.onPressed: event => {
            shelf.keyNav = true
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                if (!event.isAutoRepeat)
                    take()
                event.accepted = true
            } else if (event.key === Qt.Key_Up && currentIndex < shelf.columns && filter.visible) {
                filter.forceActiveFocus()
                event.accepted = true
            }
        }

        delegate: CapeCard {
            required property var modelData
            required property int index

            objectName: "capeCard-" + (modelData.capeId === "" ? "none" : modelData.capeId)
            width: shelf.cardWidth
            height: shelf.cardHeight
            skinFile: shelf.skinFile
            slim: shelf.slim
            file: modelData.file
            name: modelData.name
            about: Capes.about(modelData.texture || "")
            worn: modelData.worn === true
            selected: shelf.capeId === modelData.capeId
            current: grid.activeFocus && (shelf.keyNav || Pad.active) && grid.currentIndex === index
            onClicked: {
                grid.forceActiveFocus()
                shelf.keyNav = false
                grid.currentIndex = index
                shelf.picked(modelData.capeId)
            }
        }
    }

    EmptyState {
        width: parent.width
        height: parent.height - 28
        visible: shelf.capes.length > 0 && grid.count === 0
        quiet: true
        iconName: "search-x"
        title: qsTr("No cape is called \"%1\"").arg(filter.text.trim())

        Button {
            iconName: "x"
            text: qsTr("Clear the filter")
            onClicked: filter.clear()
        }
    }

    EmptyState {
        objectName: "noCapes"
        width: parent.width
        height: parent.height - 28
        visible: shelf.capes.length === 0 && !Wardrobe.loading
        iconName: Wardrobe.signedIn ? "flag" : "user-round"
        title: Wardrobe.signedIn ? qsTr("No capes on this account") : qsTr("Sign in to see your capes")
        detail: Wardrobe.signedIn ? qsTr("Minecraft gives capes away at events and on special days. Once your account has one, you can put it on here.")
                                  : qsTr("Capes belong to your Minecraft account.")

        Button {
            visible: !Wardrobe.signedIn
            variant: "primary"
            iconName: "log-in"
            text: qsTr("Sign in")
            onClicked: shelf.signInRequested()
        }
    }
}
