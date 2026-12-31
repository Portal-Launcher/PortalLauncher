import QtQuick
import Portal
import Portal.Backend

// How many recommend a project, small enough for a row or a card. Up to nine answers it says them as they are, "2 of 3":
// "100%" from one person would look better than "93%" from a thousand. Nothing at all while nobody has answered.
//
//     RatingMark { hit: row.hit }
Row {
    id: mark

    property var hit: null
    // With words, for a page's own header.
    property bool worded: false
    property color ink: Theme.textMuted
    property color inkSoft: Theme.textDim
    property int glyph: 13

    readonly property var rating: hit && Reviews.revision >= 0 ? Reviews.rating(hit) : ({})
    readonly property bool known: rating.all > 0
    readonly property bool many: known && rating.all >= 10
    readonly property string said: !known ? "" : rating.all === 1 ? (rating.yes === 1 ? qsTr("The one player who rated it recommends it") : qsTr("The one player who rated it doesn't recommend it"))
        : many ? qsTr("%1% of %2 players recommend it").arg(rating.percent).arg(Number(rating.all).toLocaleString(Qt.locale(), "f", 0))
               : qsTr("%1 of %2 players recommend it").arg(rating.yes).arg(rating.all)

    // The figure runs to its new place when somebody presses, and simply stands there on another project.
    property real shown: 0
    property string about: ""
    function follow() {
        const id = hit ? hit.id : ""
        const moves = id === about && known && shown > 0
        about = id
        run.stop()
        if (!moves) {
            shown = known ? rating.percent : 0
            return
        }
        run.to = rating.percent
        run.start()
    }
    onRatingChanged: follow()
    NumberAnimation {
        id: run
        target: mark
        property: "shown"
        duration: Theme.slow
        easing.type: Easing.OutCubic
    }

    visible: known
    spacing: 5

    Accessible.role: Accessible.StaticText
    Accessible.name: said
    Accessible.ignored: !known

    Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: "thumbs-up"
        size: mark.glyph
        color: mark.inkSoft
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: mark.worded && !mark.many ? mark.said : mark.many ? (mark.worded ? qsTr("%1% recommend it").arg(Math.round(mark.shown)) : qsTr("%1%").arg(Math.round(mark.shown))) : mark.known ? qsTr("%1 of %2").arg(mark.rating.yes).arg(mark.rating.all) : ""
        role: "meta"
        tabular: true
        color: mark.ink
        Accessible.ignored: true
    }
    Label {
        visible: mark.worded && mark.many
        anchors.verticalCenter: parent.verticalCenter
        text: mark.known ? qsTr("%1 players").arg(Number(mark.rating.all).toLocaleString(Qt.locale(), "f", 0)) : ""
        role: "meta"
        color: mark.inkSoft
        Accessible.ignored: true
    }
}
