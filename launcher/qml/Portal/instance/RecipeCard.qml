import QtQuick
import Portal

// One recipe: what goes in, and what comes out.
Rectangle {
    id: card

    // See RecipeLookup.card.
    property var recipe: ({})
    signal pressed(bool out, int place)

    readonly property var goesIn: recipe.in || []
    readonly property var comesOut: recipe.out || []
    readonly property bool patterned: recipe.width > 0
    readonly property int inColumns: {
        const n = goesIn.length
        if (patterned)
            return recipe.width
        if (recipe.kind === "smithing" || n < 2)
            return Math.max(1, n)
        if (n <= 4)
            return recipe.kind === "shapeless" ? 2 : Math.min(n, 3)
        return n <= 9 ? 3 : Math.ceil(n / 3)
    }
    readonly property int inRows: Math.max(1, Math.ceil(goesIn.length / inColumns))
    readonly property int outColumns: comesOut.length <= 3 ? 1 : Math.ceil(comesOut.length / 3)
    readonly property int outRows: Math.max(1, Math.ceil(comesOut.length / outColumns))
    readonly property int gap: 3
    readonly property int arrowRoom: 46
    readonly property int innerWidth: width - 28
    readonly property int innerHeight: 126
    // As big as they go, up to what three by three needs.
    readonly property int side: Math.max(12, Math.floor(Math.min(40, innerHeight / Math.max(inRows, outRows) - gap, (innerWidth - arrowRoom) / (inColumns + outColumns) - gap)))

    implicitHeight: 184
    radius: Theme.radiusLg
    color: Theme.surface
    border.width: 1
    border.color: Theme.line

    Item {
        id: head
        x: 14
        y: 11
        width: card.innerWidth
        height: 18

        Label {
            id: title
            text: card.recipe.title || ""
            role: "strong"
            width: Math.min(implicitWidth, parent.width * 0.62)
        }
        Label {
            anchors.right: parent.right
            anchors.baseline: title.baseline
            width: Math.min(implicitWidth, parent.width - title.width - 10)
            text: card.recipe.world || card.recipe.detail || ""
            role: "small"
            color: Theme.textMuted
        }
    }

    Row {
        x: 14
        y: 42 + Math.round((card.innerHeight - height) / 2)
        spacing: 0

        Grid {
            id: grid
            anchors.verticalCenter: parent.verticalCenter
            columns: card.inColumns
            spacing: card.gap

            Repeater {
                model: card.goesIn
                RecipeSlot {
                    required property var modelData
                    required property int index
                    place: modelData
                    side: card.side
                    onClicked: card.pressed(false, index)
                }
            }
        }
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: card.arrowRoom
            height: 20
            Icon {
                anchors.centerIn: parent
                name: "arrow-right"
                size: 18
                color: Theme.textDim
            }
        }
        Grid {
            anchors.verticalCenter: parent.verticalCenter
            columns: card.outColumns
            spacing: card.gap

            Repeater {
                model: card.comesOut
                RecipeSlot {
                    required property var modelData
                    required property int index
                    place: modelData
                    side: card.side
                    result: true
                    onClicked: card.pressed(true, index)
                }
            }
        }
    }
}
