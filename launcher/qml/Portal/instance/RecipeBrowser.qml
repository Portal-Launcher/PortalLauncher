import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Items on the left, how the chosen one is made and what it is used in on the right. What is read is the page's choice:
// an instance, or a mod nobody has installed yet.
FocusScope {
    id: tab

    required property RecipeLookup lookup
    property int gutter: 28
    property int begin: 16
    property real usable: width - gutter * 2
    // A mod from a site, with its own words for what is missing.
    property bool preview: false
    // Said under the list: where this was read from.
    property string from: ""
    readonly property bool narrow: usable < 600
    readonly property bool ready: lookup.state === "ready"
    property bool usedIn: false
    property int cursor: -1

    Connections {
        target: tab.lookup
        function onItemChanged() {
            // What nothing makes is looked up for its uses, and the other way around.
            if (tab.lookup.made === 0 && tab.lookup.used > 0)
                tab.usedIn = true
            else if (tab.lookup.used === 0 && tab.lookup.made > 0)
                tab.usedIn = false
            cards.contentY = cards.originY
        }
        function onSearchChanged() {
            if (field.text !== tab.lookup.search)
                field.text = tab.lookup.search
            tab.cursor = -1
            list.contentY = list.originY
        }
    }
    Component.onCompleted: field.text = lookup.search

    function focusSearch() {
        field.forceActiveFocus()
        field.selectAll()
    }

    function pick(number) {
        tab.usedIn = false
        tab.lookup.open(number)
    }

    function probe() {
        return tab.lookup.probe()
    }
    // For scripted runs: { search }, { row } to open one of the list, { used }, { card, place, out } to press a place, { back }
    function lab(c) {
        if (c.search !== undefined)
            field.text = c.search
        if (c.row !== undefined)
            pick(tab.lookup.items.numberAt(c.row))
        if (c.used !== undefined)
            usedIn = c.used
        if (c.place !== undefined)
            tab.lookup.openPlace(usedIn, c.card || 0, c.out === true, c.place)
        if (c.back)
            tab.lookup.back()
        if (c.scroll !== undefined)
            cards.contentY = cards.originY + c.scroll
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: tab.begin + Math.max(40, (tab.height - tab.begin - height) * 0.38)
        width: 300
        spacing: 12
        visible: tab.lookup.state === "reading" || tab.lookup.state === "fetching"

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: tab.preview ? qsTr("Looking inside") : qsTr("Reading the recipes")
            role: "title"
        }
        ProgressBar {
            width: parent.width
            value: tab.lookup.files > 0 ? tab.lookup.read / tab.lookup.files : 0
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: tab.lookup.files > 0 && !tab.preview
            text: qsTr("%1 of %2 files").arg(Number(tab.lookup.read).toLocaleString(Qt.locale(), "f", 0)).arg(Number(tab.lookup.files).toLocaleString(Qt.locale(), "f", 0))
            role: "small"
            color: Theme.textMuted
        }
    }

    EmptyState {
        readonly property string now: tab.lookup.state
        visible: now === "empty" || now === "old" || now === "failed"
        x: tab.gutter
        y: tab.begin
        width: tab.usable
        height: tab.height - tab.begin
        quiet: true
        title: now === "failed" ? qsTr("Can't look inside") : now === "old" ? qsTr("No recipes to look up") : tab.preview ? qsTr("No items") : qsTr("No recipes yet")
        detail: now === "failed" ? qsTr("The file could not be read from its site. It can still be installed.")
            : now === "old" ? qsTr("Recipes can be looked up from Minecraft 1.13 on. Older versions keep them in another way.")
            : tab.preview ? qsTr("This version adds no items and no recipes.")
            : qsTr("The game's files aren't on this PC yet. They are downloaded when you play this instance for the first time.")

        Button {
            objectName: "recipeRetry"
            visible: tab.lookup.state === "failed"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: tab.lookup.retry()
        }
    }

    Item {
        id: panes
        visible: tab.ready
        x: tab.gutter
        y: tab.begin
        width: tab.usable
        height: tab.height - y

        Item {
            id: left
            visible: !tab.narrow || tab.lookup.item < 0
            width: tab.narrow ? parent.width : Math.round(Math.max(232, Math.min(330, parent.width * 0.34)))
            height: parent.height

            SearchField {
                id: field
                objectName: "recipeSearch"
                width: parent.width
                focus: true
                placeholderText: qsTr("Search items")
                onTextChanged: if (tab.ready && text !== tab.lookup.search) tab.lookup.search = text

                Keys.onPressed: event => {
                    const n = tab.lookup.items.count
                    if ((event.key === Qt.Key_Down || event.key === Qt.Key_Up) && n > 0) {
                        tab.cursor = Math.max(0, Math.min(n - 1, tab.cursor + (event.key === Qt.Key_Down ? 1 : -1)))
                        list.positionViewAtIndex(tab.cursor, ListView.Contain)
                    } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && n > 0) {
                        tab.pick(tab.lookup.items.numberAt(Math.max(0, tab.cursor)))
                    } else {
                        return
                    }
                    event.accepted = true
                }
            }

            // The list shows what fits one place of a recipe until somebody searches or ends it.
            Item {
                id: groupBar
                y: field.height + 8
                width: parent.width
                height: visible ? 32 : 0
                visible: tab.lookup.group !== ""

                Label {
                    anchors.left: parent.left
                    anchors.right: endGroup.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: tab.lookup.group
                    role: "strong"
                }
                Button {
                    id: endGroup
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "ghost"
                    size: "sm"
                    text: qsTr("All items")
                    onClicked: tab.lookup.search = ""
                }
            }

            ListView {
                id: list
                objectName: "recipeItems"
                anchors.top: groupBar.visible ? groupBar.bottom : field.bottom
                anchors.topMargin: 8
                anchors.bottom: foot.top
                anchors.bottomMargin: 8
                width: parent.width
                clip: true
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                model: tab.lookup.items
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Items")

                SmoothWheel {
                    flickable: list
                }
                ScrollBar.vertical: ScrollBar {}

                delegate: T.ItemDelegate {
                    id: row

                    required property int index
                    required property string itemName
                    required property string owner
                    required property int number
                    required property string picture
                    readonly property bool current: tab.lookup.item === number

                    width: list.width
                    height: 46
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    Accessible.name: itemName + ", " + owner
                    onClicked: tab.pick(number)

                    background: Rectangle {
                        radius: Theme.radius
                        color: row.current ? Theme.pressed : row.hovered || tab.cursor === row.index ? Theme.hover : "transparent"
                    }

                    Image {
                        id: art
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        source: row.picture
                        sourceSize: Qt.size(64, 64)
                        asynchronous: true
                        mipmap: true
                    }
                    Column {
                        anchors.left: art.right
                        anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter

                        Label {
                            width: parent.width
                            text: row.itemName
                        }
                        Label {
                            width: parent.width
                            text: row.owner
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
            }
            EmptyState {
                visible: tab.lookup.items.count === 0
                anchors.fill: list
                quiet: true
                title: qsTr("No items found")
                detail: qsTr("Try another word. \"@create\" shows what one mod has.")
            }

            Column {
                id: foot
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14
                width: parent.width
                spacing: 2

                Label {
                    width: parent.width
                    visible: tab.from !== ""
                    text: tab.from
                    role: "small"
                    color: Theme.textDim
                }
                Label {
                    width: parent.width
                    text: qsTr("%Ln recipes", "", tab.lookup.recipes)
                    role: "small"
                    color: Theme.textMuted
                }
                Label {
                    width: parent.width
                    visible: tab.lookup.leftOut > 0 && !tab.preview
                    text: qsTr("%Ln more can't be shown", "", tab.lookup.leftOut)
                    role: "small"
                    color: Theme.textDim

                    HoverHandler {
                        id: overLeft
                    }
                    Tip {
                        side: "top"
                        text: qsTr("Some mods write recipes in a way of their own that Portal can't read.")
                        shown: overLeft.hovered
                    }
                }
            }
        }

        Item {
            id: right
            visible: !tab.narrow || tab.lookup.item >= 0
            x: tab.narrow ? 0 : left.width + 28
            width: parent.width - x
            height: parent.height

            // Said once, where the recipes are read.
            Row {
                id: notes
                width: parent.width
                spacing: 8
                visible: said.text !== ""
                height: visible ? said.height + 14 : 0

                Icon {
                    y: 1
                    name: "info"
                    size: 14
                    color: Theme.textMuted
                }
                Label {
                    id: said
                    width: parent.width - 22
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    role: "small"
                    color: Theme.textMuted
                    text: tab.preview ? (tab.lookup.gameMissing ? qsTr("Minecraft's own items have no pictures here until you have played once.") : "") : [tab.lookup.scripts !== "" ? qsTr("This instance has %1. Its scripts can change recipes in the game, which isn't shown here.").arg(tab.lookup.scripts) : "",
                           tab.lookup.gameMissing ? qsTr("Minecraft's own recipes are missing until you play this instance for the first time.") : ""].filter(t => t !== "").join(" ")
                }
            }

            EmptyState {
                visible: tab.lookup.item < 0
                y: notes.height
                width: parent.width
                height: Math.min(360, parent.height - y)
                quiet: true
                title: qsTr("Choose an item")
                detail: tab.preview ? qsTr("See how it's made and what it's used in, before you install anything.") : qsTr("See how it's made and what it's used in, without starting the game.")
            }

            Item {
                id: head
                visible: tab.lookup.item >= 0
                y: notes.height
                width: parent.width
                height: 48

                IconButton {
                    id: backButton
                    objectName: "recipeBack"
                    visible: tab.lookup.canGoBack || tab.narrow
                    width: visible ? implicitWidth : 0
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "arrow-left"
                    tip: qsTr("Back")
                    onClicked: tab.lookup.back()
                }
                Image {
                    id: picture
                    anchors.left: backButton.right
                    anchors.leftMargin: backButton.visible ? 10 : 0
                    width: 48
                    height: 48
                    source: tab.lookup.itemPicture
                    sourceSize: Qt.size(96, 96)
                    asynchronous: true
                    mipmap: true
                }
                Column {
                    anchors.left: picture.right
                    anchors.leftMargin: 14
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: tab.lookup.itemName
                        role: "heading"
                    }
                    Label {
                        width: parent.width
                        text: tab.lookup.itemOwner + "  " + tab.lookup.itemId
                        role: "small"
                        color: Theme.textMuted
                    }
                }
            }

            Segmented {
                id: modes
                objectName: "recipeModes"
                visible: tab.lookup.item >= 0
                y: head.y + head.height + 16
                value: tab.usedIn
                options: [
                    { value: false, label: qsTr("How it's made") + "  " + Number(tab.lookup.made).toLocaleString(Qt.locale(), "f", 0) },
                    { value: true, label: qsTr("Used in") + "  " + Number(tab.lookup.used).toLocaleString(Qt.locale(), "f", 0) }
                ]
                onPicked: value => {
                    tab.usedIn = value
                    cards.contentY = cards.originY
                }
            }

            GridView {
                id: cards
                objectName: "recipeCards"
                visible: tab.lookup.item >= 0
                anchors.top: modes.bottom
                anchors.topMargin: 14
                anchors.bottom: parent.bottom
                // The gap after each card is part of its cell, so the last one hangs over.
                width: parent.width + 12
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                bottomMargin: 16
                readonly property int columns: Math.max(1, Math.floor(width / 322))
                cellWidth: Math.floor(width / columns)
                cellHeight: 196
                model: tab.lookup.item < 0 ? 0 : tab.usedIn ? tab.lookup.used : tab.lookup.made

                SmoothWheel {
                    flickable: cards
                }
                ScrollBar.vertical: ScrollBar {}

                delegate: Item {
                    id: cell
                    required property int index
                    width: cards.cellWidth
                    height: cards.cellHeight

                    RecipeCard {
                        width: parent.width - 12
                        height: parent.height - 12
                        // Asked again for another item, whose first recipe has the same place.
                        recipe: tab.lookup.item >= 0 ? tab.lookup.card(tab.usedIn, cell.index) : ({})
                        onPressed: (out, place) => tab.lookup.openPlace(tab.usedIn, cell.index, out, place)
                    }
                }
            }
            EmptyState {
                visible: tab.lookup.item >= 0 && cards.count === 0
                anchors.top: modes.bottom
                width: parent.width
                height: 180
                quiet: true
                title: tab.usedIn ? qsTr("Not used in any recipe") : qsTr("No recipe makes this")
                detail: tab.usedIn ? "" : qsTr("It may be found in the world, dropped by a creature or traded for.")
            }
        }
    }
}
