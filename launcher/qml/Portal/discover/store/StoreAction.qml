import QtQuick
import Portal
import Portal.Backend
import ".."
import "../DiscoverUtil.js" as Util

// The one button of something on the front page, or how far along it is in its place.
Item {
    id: action

    // The DiscoverCardState of what it is for.
    required property var card
    property bool hot: false
    property string size: "md"
    // The lead's button is always the violet one; a card's only under the pointer.
    property bool strong: hot
    signal acted()

    readonly property bool busy: card.kind === "working" || card.kind === "queued"

    implicitWidth: busy ? pill.width : button.width
    implicitHeight: busy ? pill.height : button.height

    Button {
        id: button
        objectName: "discoverAction"
        visible: !action.busy
        size: action.size
        focusPolicy: Qt.NoFocus
        variant: action.strong && action.card.kind !== "failed" && action.card.kind !== "incompatible" ? "primary" : "secondary"
        enabled: action.card.kind !== "incompatible"
        iconName: action.card.kind === "installed" ? (action.card.pack ? "play" : "circle-check") : action.card.kind === "failed" ? "rotate-ccw" : action.card.kind === "update" ? "arrow-up" : action.card.kind === "blocked" ? "external-link" : action.card.kind === "pick" ? "plus" : "download"
        text: action.card.kind === "installed" ? qsTr("Open") : action.card.kind === "install" ? qsTr("Install") : action.card.kind === "pick" ? qsTr("Add") : action.card.kind === "incompatible" ? action.card.statusText : action.card.buttonText
        tip: action.card.kind === "pick" ? qsTr("Choose an instance") : action.card.kind === "install" ? "" : action.card.caption
        onClicked: action.acted()
    }
    Rectangle {
        id: pill
        visible: action.busy
        width: along.width + 22
        height: action.size === "sm" ? Theme.controlHeightSm : action.size === "lg" ? Theme.controlHeightLg : Theme.controlHeight
        radius: Theme.radius
        color: Theme.artTag

        Row {
            id: along
            anchors.centerIn: parent
            spacing: 8

            Spinner {
                size: 14
                color: Theme.onArt
                running: pill.visible
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: action.card.kind === "queued" ? qsTr("Queued") : qsTr("%1  %2%").arg(Util.stageTitle(action.card.statusText)).arg(Math.round(action.card.progress * 100))
                role: "strong"
                tabular: true
                color: Theme.onArt
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
