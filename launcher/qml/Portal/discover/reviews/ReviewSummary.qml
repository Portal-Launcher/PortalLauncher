import QtQuick
import Portal
import Portal.Backend
import "ReviewWords.js" as Words

// What everybody together thinks of a project: how many recommend it, of how many, moving with every answer; then the
// words they chose most, each a way to read only the reviews that say it.
Item {
    id: summary

    property var hit: null
    // The project's reviews as the backend has them: `words`, `versions`, `rush`, `tag`.
    property var page: ({})

    readonly property var rating: hit && Reviews.revision >= 0 ? Reviews.rating(hit) : ({})
    readonly property bool known: rating.all > 0
    readonly property var words: (page.words || []).filter(w => Words.tag(w[0]) !== "")
    // One version is only worth a word when it stands clearly apart: a second number beside the first says nothing.
    readonly property var apart: {
        const list = page.versions || []
        if (list.length < 2 || !known)
            return null
        const share = Math.round(100 * list[0][1] / list[0][2])
        return Math.abs(share - rating.percent) >= 12 ? { version: list[0][0], percent: share, all: list[0][2], up: share > rating.percent } : null
    }
    // Friends who said the same, from the moment somebody presses.
    readonly property var mine: hit && Reviews.revision >= 0 ? Reviews.mine(hit) : ({})
    readonly property string friends: {
        if (!hit || Reviews.revision < 0)
            return ""
        const said = Reviews.friendsSay(hit)
        const same = mine.answer > 1 ? (said.yes || []) : mine.answer === 1 ? (said.no || []) : []
        if (same.length === 0)
            return Words.friends(said)
        return same.length === 1 ? qsTr("%1 thinks so too").arg(same[0].name) : same.length === 2 ? qsTr("%1 and %2 think so too").arg(same[0].name).arg(same[1].name)
            : qsTr("%1 and %2 other friends think so too").arg(same[0].name).arg(same.length - 1)
    }

    function count(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }

    signal tagPicked(string tag)

    implicitHeight: all.height

    // The figure runs to its new place when an answer moves it.
    property real shown: 0
    property string about: ""
    onRatingChanged: {
        const id = hit ? hit.id : ""
        const moves = id === about && known && shown > 0
        about = id
        run.stop()
        if (moves) {
            run.to = rating.percent
            run.start()
        } else {
            shown = known ? rating.percent : 0
        }
    }
    NumberAnimation {
        id: run
        target: summary
        property: "shown"
        duration: Theme.slow
        easing.type: Easing.OutCubic
    }

    Column {
        id: all
        width: parent.width
        spacing: 14

        Item {
            objectName: "ratingFigure"
            visible: summary.known
            width: parent.width
            height: visible ? Math.max(figure.height, beside.height) : 0

            Accessible.role: Accessible.StaticText
            Accessible.name: summary.known ? qsTr("%1% recommend it, %2 of %3 players").arg(summary.rating.percent).arg(summary.count(summary.rating.yes)).arg(summary.count(summary.rating.all)) : ""

            Label {
                id: figure
                text: qsTr("%1%").arg(Math.round(summary.shown))
                role: "display"
                tabular: true
                font.pixelSize: 52
                height: 58
                verticalAlignment: Text.AlignVCenter
                Accessible.ignored: true
            }
            Column {
                id: beside
                anchors.left: figure.right
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.verticalCenter: figure.verticalCenter
                spacing: 2

                Label {
                    width: parent.width
                    text: qsTr("recommend it")
                    role: "title"
                    Accessible.ignored: true
                }
                Label {
                    width: parent.width
                    text: !summary.known ? "" : summary.rating.all === 1 ? qsTr("One player has rated it so far") : qsTr("%1 of %2 players").arg(summary.count(summary.rating.yes)).arg(summary.count(summary.rating.all))
                    color: Theme.textMuted
                    Accessible.ignored: true
                }
            }
        }
        Column {
            visible: summary.known && (lately.visible || newest.visible || rush.visible || friendly.visible)
            width: parent.width
            spacing: 5

            Label {
                id: friendly
                objectName: "summaryFriends"
                visible: text !== ""
                width: parent.width
                text: summary.friends
                color: Theme.accentText
                wrapMode: Text.WordWrap
            }
            Label {
                id: lately
                visible: summary.rating.lately !== undefined
                width: parent.width
                text: !visible ? "" : summary.rating.lately > summary.rating.percent ? qsTr("Recently better: %1% in the last three months").arg(summary.rating.lately) : qsTr("Recently worse: %1% in the last three months").arg(summary.rating.lately)
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Label {
                id: newest
                visible: summary.apart !== null
                width: parent.width
                text: !visible ? "" : summary.apart.up ? qsTr("Version %1 does better: %2% of %3 players recommend it").arg(summary.apart.version).arg(summary.apart.percent).arg(summary.count(summary.apart.all))
                                                       : qsTr("Version %1 does worse: %2% of %3 players recommend it").arg(summary.apart.version).arg(summary.apart.percent).arg(summary.count(summary.apart.all))
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Label {
                id: rush
                visible: (summary.page.rush || 0) > 0
                width: parent.width
                text: visible ? qsTr("%1 of these came on one day").arg(summary.count(summary.page.rush)) : ""
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
        }
        Flow {
            objectName: "ratingWords"
            visible: summary.words.length > 0
            width: parent.width
            spacing: 7

            Repeater {
                model: summary.words
                Chip {
                    required property var modelData
                    checkable: false
                    quiet: true
                    checked: summary.page.tag === modelData[0]
                    text: Words.tag(modelData[0])
                    count: modelData[1]
                    onClicked: summary.tagPicked(modelData[0])
                }
            }
        }
        Label {
            objectName: "ratingNone"
            visible: !summary.known
            width: parent.width
            text: Reviews.available ? qsTr("No ratings yet. Yours can be the first.") : qsTr("No ratings yet")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
        }
    }
}
