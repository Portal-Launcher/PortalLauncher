import QtQuick
import Portal
import Portal.Backend
import ".."
import "../../Format.js" as Format
import "ReviewWords.js" as Words

// What somebody has reviewed, for their profile. It takes no room while there is nothing the reader may see, and
// never says that there is more.
//
//     PersonReviews { width: parent.width; personId: person.id; onOpened: hit => page.navigate("discover", { projectId: hit.id, type: hit.type }) }
Item {
    id: reviews

    property string personId: ""
    property int most: 6
    property string title: qsTr("Reviews")
    readonly property var said: personId !== "" && Reviews.revision >= 0 ? Reviews.person(personId) : ({ state: "off", reviews: [] })
    readonly property var rows: said.reviews
    property bool all: false

    signal opened(var hit)

    visible: rows.length > 0
    implicitHeight: visible ? column.height : 0

    Column {
        id: column
        width: parent.width
        spacing: 10

        Label {
            text: reviews.title
            role: "title"
        }
        Repeater {
            model: reviews.rows.slice(0, reviews.all ? 100 : reviews.most)

            Item {
                id: row
                required property var modelData
                readonly property var answer: Words.answer(modelData.answer)
                readonly property bool hot: near.hovered || activeFocus

                width: column.width
                height: Math.max(76, words.height + 32)
                activeFocusOnTab: true

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("%1: %2").arg(modelData.hit.title).arg(answer.label)
                Accessible.description: modelData.words || ""
                Accessible.onPressAction: reviews.opened(modelData.hit)
                Keys.onReturnPressed: reviews.opened(modelData.hit)
                Keys.onEnterPressed: reviews.opened(modelData.hit)
                Keys.onSpacePressed: reviews.opened(modelData.hit)

                HoverHandler {
                    id: near
                    cursorShape: Qt.PointingHandCursor
                }
                TapHandler {
                    onTapped: reviews.opened(row.modelData.hit)
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusLg
                    color: row.hot ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: Theme.line
                }
                DiscoverIcon {
                    x: 16
                    y: 16
                    size: 44
                    source: row.modelData.hit.icon
                    name: row.modelData.hit.title
                }
                Column {
                    id: words
                    x: 76
                    y: 16
                    width: parent.width - x - 18
                    spacing: 3

                    Row {
                        width: parent.width
                        spacing: 8
                        Label {
                            width: Math.min(implicitWidth, parent.width - verdict.width - 8)
                            text: row.modelData.hit.title
                            role: "strong"
                        }
                        Row {
                            id: verdict
                            spacing: 5
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: row.answer.icon
                                size: 14
                                color: row.modelData.answer === 1 ? Theme.textMuted : Theme.accentText
                            }
                            Label {
                                text: row.answer.label
                                color: Theme.textMuted
                            }
                        }
                    }
                    Label {
                        width: parent.width
                        text: [Words.time(row.modelData.minutes, row.modelData.kind), Format.agoInside(row.modelData.changed || row.modelData.at)].join(", ")
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        visible: text !== ""
                        // As wide as a line is easy to read, and in one piece: the whole of it is on the project's page.
                        width: Math.min(parent.width, 760)
                        topPadding: 5
                        text: (row.modelData.words || "").replace(/\s+/g, " ").trim()
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                        maximumLineCount: 3
                        lineHeight: 1.35
                    }
                }
                FocusRing {
                    visible: row.activeFocus
                    ringRadius: Theme.radiusLg
                }
            }
        }
        Button {
            visible: reviews.rows.length > reviews.most && !reviews.all
            variant: "ghost"
            text: qsTr("Show all %1").arg(reviews.rows.length)
            onClicked: reviews.all = true
        }
    }
}
