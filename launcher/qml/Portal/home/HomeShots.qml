import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// What stands in the place of the packs to try when they could not be had: your own screenshots, and in the
// places left what is wrong with a way to try again. As high as the packs would be, so nothing moves.
FocusScope {
    id: row

    property var shots: []
    // How many stand side by side, how wide each is and what is between them.
    property int across: 4
    property real cardWidth: 298
    property real between: 16
    // How high what is wrong stands when it is alone; 0 is as high as a picture.
    property real noteHeight: 0
    // Where a picture was taken, by its entry.
    property var placeOf: shot => ""

    // Whether it is the internet that is missing, or the site that does not answer.
    property bool lost: true
    // Somebody is about to press something here. Try again keeps the focus after a click, and what it waits for may come.
    readonly property bool held: over.hovered && !overNote.hovered || activeFocus && !retry.activeFocus
    // The keyboard is on Try again.
    readonly property bool keyed: retry.visualFocus

    // Try again gets the keyboard.
    function enter() {
        retry.forceActiveFocus(Qt.TabFocusReason)
    }

    HoverHandler {
        id: over
    }

    readonly property int coverHeight: Math.round(cardWidth * 9 / 16)
    readonly property var taken: shots.slice(0, across)

    signal opened()
    signal retried(bool keyed)
    signal arrived(Item card)

    HomeSection {
        id: heading
        width: parent.width
        title: row.taken.length > 0 ? qsTr("Screenshots") : qsTr("Packs to try")

        Button {
            objectName: "homeShotsLink"
            visible: row.taken.length > 0
            size: "sm"
            variant: "ghost"
            text: qsTr("All screenshots")
            trailingIconName: "arrow-right"
            onClicked: row.opened()
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            Accessible.onPressAction: clicked()
        }
    }

    Repeater {
        model: row.taken

        Item {
            id: card
            required property var modelData
            required property int index
            readonly property string place: row.placeOf(modelData)
            readonly property string when: Format.ago(modelData.taken)
            readonly property bool hot: hover.hovered || activeFocus

            objectName: "homeShotCard" + index
            x: index * (row.cardWidth + row.between)
            y: heading.height
            width: row.cardWidth
            height: row.coverHeight + 56

            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus) row.arrived(card)
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Screenshot")
            Accessible.description: place.length > 0 ? qsTr("%1, %2").arg(place).arg(Format.agoInside(modelData.taken)) : when
            Accessible.onPressAction: row.opened()
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) row.opened() }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) row.opened() }
            Keys.onSpacePressed: event => { if (!event.isAutoRepeat) row.opened() }

            HoverHandler {
                id: hover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: row.opened()
            }

            Cover {
                id: cover
                width: parent.width
                height: row.coverHeight
                source: card.modelData.thumbnail
                radius: Theme.radiusLg
                zoom: card.hot ? Theme.artZoom : 1

                Behavior on zoom {
                    NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
            FocusRing {
                anchors.fill: cover
                visible: card.activeFocus
                ringRadius: Theme.radiusLg
            }
            Label {
                id: title
                y: cover.height + 10
                width: parent.width
                text: card.place.length > 0 ? card.place : card.when
                role: "strong"
            }
            Label {
                anchors.top: title.bottom
                anchors.topMargin: 2
                width: parent.width
                visible: card.place.length > 0
                text: card.when
                role: "small"
                color: Theme.textMuted
            }
        }
    }

    HomePanel {
        id: note
        objectName: "homePicksNote"
        visible: row.taken.length < row.across
        x: row.taken.length * (row.cardWidth + row.between)
        y: heading.height
        width: row.width - x
        height: row.noteHeight > 0 ? row.noteHeight : row.coverHeight

        // Resting on what is wrong does not keep it there once it is right.
        HoverHandler {
            id: overNote
        }

        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width, 440)
            spacing: 4

            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: row.lost ? qsTr("No connection") : qsTr("Can't load packs to try")
                role: "strong"
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: row.lost ? qsTr("Packs to try show up here when you're online.") : qsTr("The site answered with an error. It usually clears up within minutes.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Item {
                width: 1
                height: 8
            }
            Button {
                id: retry
                objectName: "homePicksRetry"
                anchors.horizontalCenter: parent.horizontalCenter
                size: "sm"
                iconName: "refresh-cw"
                text: qsTr("Try again")
                onClicked: row.retried(visualFocus)
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                Accessible.onPressAction: clicked()
            }
        }
    }
}
