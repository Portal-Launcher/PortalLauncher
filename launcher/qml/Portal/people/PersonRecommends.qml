import QtQuick
import Portal
import Portal.Backend
import "../discover"
import "../discover/reviews/ReviewWords.js" as Words

// What somebody recommends: up to three, their own sentence first, because that is what nobody else has. The rest is in
// the place Reviews.
ProfileSection {
    id: part

    property string personId: ""
    property var rows: []
    readonly property var shown: {
        const yes = rows.filter(r => r.answer > 1)
        return yes.filter(r => (r.words || "").length > 0).concat(yes.filter(r => !(r.words || "").length)).slice(0, grid.columns === 1 ? 2 : grid.columns)
    }

    signal opened(var hit)

    visible: shown.length > 0
    title: qsTr("Recommends")

    Grid {
        id: grid
        width: parent.width
        columns: width >= 860 ? 3 : width >= 560 ? 2 : 1
        columnSpacing: 14
        rowSpacing: 14
        readonly property bool worded: part.shown.some(r => (r.words || "").length > 0)

        Repeater {
            model: part.shown

            Rectangle {
                id: card
                required property var modelData
                required property int index
                readonly property string words: modelData.words || ""
                readonly property bool lit: over.hovered || activeFocus
                objectName: "recommends-" + index

                width: Math.floor((grid.width - (grid.columns - 1) * 14) / grid.columns)
                height: grid.worded ? 176 : 72
                radius: Theme.radiusLg
                color: lit ? Theme.raised : Theme.surface
                border.width: 1
                border.color: Theme.line
                activeFocusOnTab: true

                Accessible.role: Accessible.Button
                Accessible.name: modelData.hit.title
                Accessible.description: words
                Accessible.onPressAction: part.opened(modelData.hit)
                Keys.onReturnPressed: part.opened(modelData.hit)
                Keys.onEnterPressed: part.opened(modelData.hit)
                Keys.onSpacePressed: part.opened(modelData.hit)
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: part.opened(card.modelData.hit) }

                Label {
                    visible: grid.worded
                    x: 18
                    y: 16
                    width: parent.width - 36
                    height: 88
                    text: card.words.length > 0 ? card.words : card.modelData.hit.summary || ""
                    textFormat: Text.PlainText
                    font.pixelSize: 16
                    lineHeight: 1.3
                    wrapMode: Text.Wrap
                    maximumLineCount: 4
                    color: card.words.length > 0 ? Theme.text : Theme.textDim
                }
                Item {
                    x: 18
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 14
                    width: parent.width - 36
                    height: 42
                    DiscoverIcon {
                        id: icon
                        size: 42
                        source: card.modelData.hit.icon
                        name: card.modelData.hit.title
                    }
                    Column {
                        x: 54
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x
                        spacing: 2
                        Label { width: parent.width; text: card.modelData.hit.title; role: "strong" }
                        Label { width: parent.width; text: Words.time(card.modelData.minutes, card.modelData.kind); role: "small"; color: Theme.textMuted }
                    }
                }
                FocusRing { visible: card.activeFocus; ringRadius: Theme.radiusLg }
            }
        }
    }
}
