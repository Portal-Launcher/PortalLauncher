import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// The pack somebody plays most, by the picture its makers gave it, or in one of Portal's own scenes with the pack's
// icon beside its name. One nobody knows any more is a row like the others: `usable` says which.
Item {
    id: lead

    property var pack: ({})            // { key, seconds? }
    property bool pinned: false
    property bool pinning: false

    signal opened()
    signal pinToggled()

    readonly property var about: pack.key && People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool usable: about.state === "ready"
    readonly property bool own: usable && String(about.picture || "").length === 0
    readonly property string picture: !usable ? "" : own ? Scenes.picture(Scenes.suited(pack.key, about.title || "")) : String(about.picture)
    readonly property bool lit: hover.hovered || lead.activeFocus

    activeFocusOnTab: usable

    Accessible.role: Accessible.Button
    Accessible.name: title.text
    Accessible.description: hours.text
    Accessible.onPressAction: lead.opened()
    Keys.onReturnPressed: lead.opened()
    Keys.onEnterPressed: lead.opened()
    Keys.onSpacePressed: lead.opened()

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: lead.opened()
    }
    Cover {
        anchors.fill: parent
        source: lead.picture
        radius: Theme.radiusLg
        placeholder: Theme.raised
        decodeSize: Qt.size(1280, 720)
        zoom: lead.lit && !Theme.reduceMotion ? 1.03 : 1
        Behavior on zoom { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }
    // The words stand at the foot on the left, on whatever the picture has there.
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.88) }
            GradientStop { position: 0.38; color: Theme.alpha(Theme.obsidian, 0.62) }
            GradientStop { position: 0.75; color: Theme.alpha(Theme.obsidian, 0.06) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0) }
        }
        border.width: 1
        border.color: lead.lit ? Theme.onArtLineStrong : Theme.onArtRim
    }
    FocusRing {
        visible: lead.activeFocus
        ringRadius: Theme.radiusLg
    }
    Cover {
        id: mark
        visible: lead.own && String(lead.about.icon || "").length > 0
        x: 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        width: 44
        height: 44
        radius: Theme.radius
        source: visible ? lead.about.icon : ""
        placeholder: Theme.raised
        decodeSize: Qt.size(88, 88)
    }
    Column {
        x: mark.visible ? 76 : 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        width: parent.width * 0.62 - x
        spacing: 2

        Label {
            id: title
            width: parent.width
            text: lead.about.title || ""
            role: "heading"
            color: Theme.onArt
        }
        Label {
            id: hours
            width: parent.width
            visible: text.length > 0
            text: lead.pack.seconds > 0 ? PeopleWords.hoursLong(lead.pack.seconds) : ""
            tabular: true
            color: Theme.onArtMuted
        }
    }
    Loader {
        active: lead.pinning
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        sourceComponent: Rectangle {
            width: 32
            height: 32
            radius: Theme.radius
            color: Theme.alpha(Theme.obsidian, 0.7)

            IconButton {
                anchors.centerIn: parent
                extent: 28
                iconSize: 14
                iconName: "pin"
                active: lead.pinned
                tip: lead.pinned ? qsTr("No longer first") : qsTr("Show it first")
                onClicked: lead.pinToggled()
            }
        }
    }
}
