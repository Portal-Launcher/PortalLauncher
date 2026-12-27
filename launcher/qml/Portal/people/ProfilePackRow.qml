import QtQuick
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A pack further down the list of what somebody plays: a small picture, its name, their hours, and how those stand to
// the pack they played most.
Item {
    id: row

    property var pack: ({})            // { key, seconds? }
    property real most: 0              // the hours of the one at the top, in seconds

    signal opened()

    readonly property var about: pack.key && People.revision >= 0 ? People.pack(pack.key) : ({})
    readonly property bool known: about.state === "ready"
    readonly property bool lit: hover.hovered || row.activeFocus

    implicitHeight: 78
    activeFocusOnTab: known

    Accessible.role: known ? Accessible.Button : Accessible.StaticText
    Accessible.name: title.text
    Accessible.description: hours.text
    Accessible.onPressAction: open()
    Keys.onReturnPressed: open()
    Keys.onEnterPressed: open()
    Keys.onSpacePressed: open()
    function open() {
        if (known)
            row.opened()
    }

    HoverHandler {
        id: hover
        enabled: row.known
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        enabled: row.known
        onTapped: row.open()
    }
    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: row.lit ? Theme.raised : Theme.surface
        border.width: 1
        border.color: Theme.line
    }
    Cover {
        id: art
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 104
        height: 58
        source: row.about.state === "loading" || !row.pack.key ? ""
              : String(row.about.picture || "").length > 0 ? row.about.picture : Scenes.picture(Scenes.suited(row.pack.key, row.about.title || ""))
        radius: Theme.radius
        placeholder: Theme.raised
        decodeSize: Qt.size(320, 180)
    }
    Label {
        id: title
        x: art.x + art.width + 16
        y: bar.visible ? 17 : Math.round((parent.height - height) / 2)
        width: (hours.visible ? hours.x : parent.width - 18) - x - 12
        text: row.known ? row.about.title : row.about.state === "loading" ? " " : qsTranslate("ProfilePackCard", "A pack no longer listed")
        role: "strong"
        color: row.known ? Theme.text : Theme.textMuted
    }
    Label {
        id: hours
        visible: text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 18
        anchors.baseline: title.baseline
        text: row.pack.seconds > 0 ? PeopleWords.hoursLong(row.pack.seconds) : ""
        tabular: true
        color: Theme.textMuted
    }
    Rectangle {
        id: bar
        visible: row.most > 0 && row.pack.seconds > 0
        x: title.x
        y: 50
        width: parent.width - x - 18
        height: 4
        radius: 2
        color: Theme.hover

        Rectangle {
            width: Math.max(4, Math.round(parent.width * Math.min(1, (row.pack.seconds || 0) / Math.max(1, row.most))))
            height: parent.height
            radius: 2
            color: Theme.accent
        }
    }
    FocusRing {
        visible: row.activeFocus
        ringRadius: Theme.radiusLg
    }
}
