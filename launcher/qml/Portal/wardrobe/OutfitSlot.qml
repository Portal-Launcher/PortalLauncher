import QtQuick
import QtQuick.Shapes
import Portal

// The outfits tab before there are any: where the first card will stand, the size and
// shape of one, already holding the look on the stage, with the one button that saves it.
// What an outfit is goes underneath, once.
Item {
    id: slot

    property var skin: null          // the skin on the stage
    property bool slim: false
    property url capeFile
    property string capeName
    property bool canTie: true       // outfits can be tied to instances in this launcher

    signal saveRequested()

    readonly property int gap: 12
    readonly property real cardWidth: width >= 520 ? Math.floor((width - gap) / 2) : width
    // Narrow, the button goes under the words instead of squeezing them.
    readonly property bool stacked: cardWidth - 92 - save.implicitWidth < 150

    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("No outfits yet")
    Accessible.description: about.text

    Item {
        id: card
        objectName: "outfitSlot"
        y: 8
        width: slot.cardWidth
        height: slot.stacked ? 92 + save.height + 12 : 92

        // Dashed like every place that waits for its first item; drawn solid it would read as a card that failed.
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: Theme.lineStrong
                strokeWidth: 1
                strokeStyle: ShapePath.DashLine
                dashPattern: [4, 3]
                fillColor: "transparent"

                PathRectangle {
                    x: 0.5
                    y: 0.5
                    width: card.width - 1
                    height: card.height - 1
                    radius: Theme.radiusLg
                }
            }
        }

        // Where an outfit card has its figure.
        Rectangle {
            id: well
            x: 8
            y: 8
            width: 64
            height: 76
            radius: Theme.radius
            color: Theme.sunken

            StillFigure {
                anchors.fill: parent
                anchors.topMargin: 3
                // With no skin it is the plain stand-in, the shape an outfit will have.
                file: slot.skin ? slot.skin.file : ""
                slim: slot.slim
                cape: slot.capeFile
                shadow: false
            }
        }

        Column {
            x: well.x + well.width + 14
            y: 8 + Math.round((76 - height) / 2)
            width: (slot.stacked ? card.width : save.x - 12) - x - 12
            spacing: 3

            Label {
                width: parent.width
                text: slot.skin !== null ? slot.skin.name : qsTr("No skin chosen")
                role: "strong"
            }
            Label {
                width: parent.width
                text: slot.skin === null ? qsTr("Pick a skin first, then save it as an outfit.")
                      : [slot.slim ? qsTr("Slim arms") : qsTr("Classic arms"), slot.capeName.length > 0 ? slot.capeName : qsTr("No cape")].join(", ")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 2
            }
        }

        Button {
            id: save
            objectName: "saveFirstOutfit"
            x: slot.stacked ? well.x : card.width - width - 14
            y: slot.stacked ? 92 : Math.round((92 - height) / 2)
            width: Math.min(implicitWidth, card.width - 28)
            variant: "primary"
            size: "sm"
            iconName: "bookmark-plus"
            enabled: slot.skin !== null
            text: qsTr("Save this look")
            onClicked: slot.saveRequested()
        }
    }

    Label {
        id: about
        y: card.y + card.height + 16
        width: Math.min(slot.width, 520)
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        lineHeight: 1.3
        text: slot.canTie
              ? qsTr("An outfit keeps a skin with its arm style and cape. Wear one in a click, or tie it to an instance so it goes on when that instance starts.")
              : qsTr("An outfit keeps a skin with its arm style and cape, so the whole look goes on in a click.")
    }
}
