import QtQuick
import Portal
import Portal.Backend
import "../home"

// The top of a profile in every place but the first: small, so what the place is about begins right under it. The same
// picture, face and name, and the one thing to do right now.
Item {
    id: head

    property string uuid
    property string name
    property string goesBy: ""
    property string standing: ""
    property string picture: ""
    property bool playing: false
    property alias actions: slot.data

    signal faceOpened()

    implicitHeight: 124

    HomeArt {
        id: art
        anchors.fill: parent
        source: head.picture
        radius: Theme.radiusXl
        zoom: 1
        scrim: 0
        side: 0
        focusY: 0.42
    }
    Rectangle {
        anchors.fill: art
        radius: art.radius
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.84) }
            GradientStop { position: 0.6; color: Theme.alpha(Theme.obsidian, 0.56) }
            GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.3) }
        }
        border.width: 1
        border.color: Theme.onArtRim
    }
    PersonFace {
        id: face
        x: 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 1
        size: 104
        uuid: head.uuid
        name: head.name
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: head.faceOpened() }
    }
    Column {
        id: words
        x: face.x + face.width + 18
        anchors.verticalCenter: parent.verticalCenter
        width: slot.x - x - 16
        spacing: 2

        Row {
            width: parent.width
            spacing: 10
            Label {
                id: nameLabel
                width: Math.min(implicitWidth, parent.width)
                text: head.name
                role: "hero"
                font.capitalization: Font.MixedCase
                font.pixelSize: 38
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 20
                color: Theme.onArt
                Accessible.role: Accessible.Heading
            }
            Label {
                visible: text.length > 0 && width > 30
                anchors.baseline: nameLabel.baseline
                width: Math.min(implicitWidth, parent.width - nameLabel.width - 10)
                text: head.goesBy
                textFormat: Text.PlainText
                role: "title"
                color: Theme.onArtMuted
            }
        }
        Label {
            visible: text.length > 0
            width: parent.width
            text: head.standing
            role: "strong"
            color: head.playing ? Theme.onArt : Theme.onArtMuted
        }
    }
    Row {
        id: slot
        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
