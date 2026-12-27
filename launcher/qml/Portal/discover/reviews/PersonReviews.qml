import QtQuick
import Portal
import Portal.Backend
import ".."
import "../../Format.js" as Format
import "ReviewWords.js" as Words

// What somebody has reviewed, for their profile: two beside each other where there is room, each as high as its own
// words. It takes no room while there is nothing the reader may see, and never says that there is more. Your own can be
// changed or removed right here.
//
//     PersonReviews { width: parent.width; personId: person.id; onOpened: hit => page.navigate("discover", { projectId: hit.id, type: hit.type }) }
Item {
    id: reviews

    property string personId: ""
    property bool own: false
    property int most: 6
    property string title: qsTr("Reviews")
    readonly property var said: personId !== "" && Reviews.revision >= 0 ? Reviews.person(personId) : ({ state: "off", reviews: [] })
    readonly property var rows: said.reviews
    readonly property var shown: rows.slice(0, all ? 100 : most)
    readonly property int columns: width >= 900 && rows.length > 1 ? 2 : 1
    property bool all: false

    signal opened(var hit)
    signal changeRequested(var review)

    visible: rows.length > 0
    implicitHeight: visible ? column.height : 0

    Column {
        id: column
        width: parent.width
        spacing: 16

        Label {
            text: reviews.title
            role: "heading"
            font.pixelSize: 21
        }
        Row {
            width: parent.width
            spacing: 14

            Repeater {
                model: reviews.columns

                Column {
                    id: half
                    required property int index
                    width: Math.floor((column.width - (reviews.columns - 1) * 14) / reviews.columns)
                    spacing: 14

                    Repeater {
                        // Read across: the first at the left, the second at the right.
                        model: reviews.shown.filter((review, at) => at % reviews.columns === half.index)

                        Item {
                            id: row
                            required property var modelData
                            readonly property var answer: Words.answer(modelData.answer)
                            readonly property var tags: (modelData.tags || []).map(t => Words.tag(t)).filter(t => t !== "")
                            readonly property bool hot: near.hovered || activeFocus

                            objectName: "personReview-" + (modelData.hit.id || "")
                            width: half.width
                            height: words.height + 36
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
                            Column {
                                id: words
                                x: 18
                                y: 18
                                width: parent.width - 36
                                spacing: 14

                                Item {
                                    width: parent.width
                                    height: 52

                                    DiscoverIcon {
                                        id: icon
                                        size: 52
                                        source: row.modelData.hit.icon
                                        name: row.modelData.hit.title
                                    }
                                    Column {
                                        x: 66
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: (ways.visible ? ways.x - 10 : parent.width) - x
                                        spacing: 3

                                        Label {
                                            width: parent.width
                                            text: row.modelData.hit.title
                                            role: "title"
                                        }
                                        Row {
                                            width: parent.width
                                            spacing: 6

                                            Icon {
                                                id: thumb
                                                anchors.verticalCenter: parent.verticalCenter
                                                name: row.answer.icon
                                                size: 15
                                                color: row.modelData.answer === 1 ? Theme.textMuted : Theme.accentText
                                            }
                                            Label {
                                                id: verdict
                                                text: row.answer.label
                                                role: "strong"
                                                color: row.modelData.answer === 1 ? Theme.textMuted : Theme.text
                                            }
                                            Label {
                                                width: parent.width - thumb.width - verdict.width - 16
                                                leftPadding: 4
                                                text: [Words.time(row.modelData.minutes, row.modelData.kind), Format.agoInside(row.modelData.changed || row.modelData.at)].join(", ")
                                                color: Theme.textMuted
                                            }
                                        }
                                    }
                                    IconButton {
                                        id: ways
                                        objectName: "personReviewMore"
                                        visible: reviews.own
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        extent: 32
                                        iconName: "ellipsis"
                                        tip: qsTr("More")
                                        onClicked: {
                                            ownMenu.review = row.modelData
                                            ownMenu.popup(ways, ways.width - 200, ways.height + 4)
                                        }
                                    }
                                }
                                Label {
                                    visible: text !== ""
                                    width: parent.width
                                    // In one piece: the whole of it is on the project's page.
                                    text: (row.modelData.words || "").replace(/\s+/g, " ").trim()
                                    textFormat: Text.PlainText
                                    font.pixelSize: 15
                                    wrapMode: Text.Wrap
                                    elide: Text.ElideRight
                                    maximumLineCount: 6
                                    lineHeight: 1.35
                                }
                                Label {
                                    visible: row.tags.length > 0
                                    width: parent.width
                                    text: row.tags.join(", ")
                                    role: "small"
                                    color: Theme.textMuted
                                    wrapMode: Text.WordWrap
                                }
                            }
                            FocusRing {
                                visible: row.activeFocus
                                ringRadius: Theme.radiusLg
                            }
                        }
                    }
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

    // A removal the service refused. A project's own page may be open behind this one and says its own.
    Connections {
        target: Reviews
        enabled: reviews.own && reviews.visible
        function onRefused(code, message) { App.toast("error", qsTr("That did not work"), message) }
    }

    LazyMenu {
        id: ownMenu
        property var review: null
        prebuild: false
        menu: Menu {
            MenuItem {
                objectName: "personReviewEdit"
                text: qsTr("Edit your review")
                iconName: "pencil"
                onTriggered: reviews.changeRequested(ownMenu.review)
            }
            MenuItem {
                objectName: "personReviewRemove"
                text: qsTr("Remove your review")
                iconName: "trash-2"
                destructive: true
                onTriggered: gone.open()
            }
        }
    }
    LazyDialog {
        id: gone
        dialog: Dialog {
            id: goneDialog
            objectName: "personReviewGone"
            title: qsTr("Remove your review?")
            subtitle: qsTr("This also deletes the review you wrote. This can't be undone.")
            actions: [
                Button {
                    text: qsTr("Cancel")
                    onClicked: goneDialog.close()
                },
                Button {
                    objectName: "personReviewGoneConfirm"
                    variant: "danger"
                    text: qsTr("Remove")
                    onClicked: {
                        goneDialog.close()
                        Reviews.remove(ownMenu.review)
                    }
                }
            ]
        }
    }
}
