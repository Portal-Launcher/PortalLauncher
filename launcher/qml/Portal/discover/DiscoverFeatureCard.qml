import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// A featured modpack on the front page: cover art edge to edge, with the
// name and the install action sitting on it.
Item {
    id: feature

    property var hit: null

    signal opened()
    signal installRequested(Item anchor)
    signal instanceRequested(string instanceId)

    readonly property bool hot: hover.hovered || activeFocus
    readonly property color ink: "#ffffff"

    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: hit ? hit.title : ""
    Accessible.description: hit ? hit.summary : ""
    Accessible.onPressAction: feature.opened()

    Keys.onReturnPressed: event => event.modifiers & Qt.ControlModifier ? feature.act() : feature.opened()
    Keys.onEnterPressed: event => event.modifiers & Qt.ControlModifier ? feature.act() : feature.opened()
    Keys.onSpacePressed: feature.opened()

    function act() {
        if (card.kind === "installed")
            feature.instanceRequested(card.info.instanceId)
        else if (card.kind === "failed")
            Discover.retry(card.job)
        else if (card.primary)
            feature.installRequested(button)
    }

    DiscoverCardState {
        id: card
        hit: feature.hit
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    Cover {
        id: art
        anchors.fill: parent
        source: feature.hit ? feature.hit.cover : ""
        pixelated: true
        decodeSize: Qt.size(384, 216)
        zoom: feature.hot ? 1.05 : 1.0
        scrim: 0.9
        dim: feature.hot ? 0.0 : 0.08

        Behavior on zoom {
            NumberAnimation { duration: Theme.slow * 1.6; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
        Behavior on dim {
            NumberAnimation { duration: Theme.normal }
        }
    }
    MouseArea {
        anchors.fill: parent
        onClicked: feature.opened()
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: feature.hot ? Theme.lineStrong : Theme.line
    }

    // Where it comes from, top left.
    Rectangle {
        x: 12
        y: 12
        width: origin.width + 16
        height: 24
        radius: 6
        color: Qt.rgba(0.03, 0.02, 0.06, 0.78)

        DiscoverSourceMark {
            id: origin
            anchors.centerIn: parent
            source: feature.hit ? feature.hit.source : ""
            alsoOn: feature.hit ? feature.hit.alsoOn : ""
            size: 13
            labelled: true
            labelColor: feature.ink
        }
    }

    Label {
        id: summary
        x: 18
        anchors.bottom: meta.top
        anchors.bottomMargin: 10
        width: parent.width - 36
        text: feature.hit ? feature.hit.summary : ""
        color: Qt.rgba(1, 1, 1, 0.82)
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.25
    }
    Label {
        x: 18
        anchors.bottom: summary.top
        anchors.bottomMargin: 6
        width: parent.width - 36
        text: feature.hit ? feature.hit.title : ""
        role: "display"
        font.pixelSize: parent.width < 400 ? 24 : 28
        color: feature.ink
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        lineHeight: 1.05
    }

    Row {
        id: meta
        x: 18
        anchors.verticalCenter: button.verticalCenter
        spacing: 12

        Label {
            // The sites do not say how many mods a pack holds.
            visible: feature.hit !== null && feature.hit.modCount > 0
            text: feature.hit ? Format.count(feature.hit.modCount, qsTr("1 mod"), qsTr("%1 mods")) : ""
            role: "meta"
            color: Qt.rgba(1, 1, 1, 0.78)
        }
        Label {
            text: feature.hit ? feature.hit.gameVersions[0] : ""
            role: "meta"
            color: Qt.rgba(1, 1, 1, 0.78)
        }
        Label {
            text: feature.hit && feature.hit.loaders.length > 0 ? Discover.loaderLabel(feature.hit.loaders[0]) : ""
            role: "meta"
            color: Qt.rgba(1, 1, 1, 0.78)
        }
        Row {
            spacing: 5
            Icon {
                name: "download"
                size: 12
                color: Qt.rgba(1, 1, 1, 0.78)
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: feature.hit ? Util.shortCount(feature.hit.downloads) : ""
                role: "meta"
                color: Qt.rgba(1, 1, 1, 0.78)
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }

    Button {
        id: button
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 14
        visible: card.kind !== "working" && card.kind !== "queued"
        focusPolicy: Qt.NoFocus
        // Only the card under the pointer gets the violet button.
        variant: feature.hot && card.kind !== "installed" && card.kind !== "failed" ? "primary" : "secondary"
        iconName: card.kind === "installed" ? "play" : card.kind === "failed" ? "rotate-ccw" : card.kind === "update" ? "arrow-up" : card.kind === "blocked" ? "external-link" : "download"
        text: card.kind === "installed" ? qsTr("Open") : card.buttonText
        tip: card.kind === "installed" ? qsTr("In your library") : card.kind === "failed" || card.kind === "update" || card.kind === "blocked" ? card.caption : qsTr("Creates a new instance")
        onClicked: feature.act()
    }

    // Progress takes the button's place and runs along the bottom edge.
    Rectangle {
        visible: card.kind === "working" || card.kind === "queued"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 14
        width: progressRow.width + 22
        height: 34
        radius: Theme.radius
        color: Qt.rgba(0.03, 0.02, 0.06, 0.82)

        Row {
            id: progressRow
            anchors.centerIn: parent
            spacing: 8

            Spinner {
                size: 14
                color: feature.ink
                running: parent.parent.visible
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: card.kind === "queued" ? qsTr("Queued") : qsTr("%1  %2%").arg(card.statusText).arg(Math.round(card.progress * 100))
                role: "strong"
                tabular: true
                color: feature.ink
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    Rectangle {
        visible: card.kind === "working"
        x: 1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        width: (parent.width - 2) * card.progress
        height: 3
        bottomLeftRadius: Theme.radiusLg
        color: Theme.accent
    }

    FocusRing {
        visible: feature.activeFocus
        ringRadius: Theme.radiusLg
    }
}
