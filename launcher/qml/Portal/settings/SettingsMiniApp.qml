import QtQuick
import Portal
import Portal.Backend

// A small drawing of the app in one look, for the theme picker. It uses the
// fixed colors of that look, not the current theme, and the live accent.
Item {
    id: mini

    property string look: "dark"
    // Another accent than the one in use, for a theme that is only being looked at.
    property color accent: Theme.accent

    // How round its own corners are, for a drawing that stands in a round frame.
    property real corner: 0

    readonly property var tones: Theme.looks[look]
    readonly property real unit: width / 200
    readonly property real sideWidth: Math.round(46 * unit)
    readonly property real barHeight: Math.round(18 * unit)

    implicitWidth: 200
    implicitHeight: Math.round(width * 0.62)

    // A drawing; the tile around it carries the name.
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        radius: mini.corner
        color: mini.tones.sunken
    }

    // Sidebar
    Rectangle {
        x: Math.round(8 * mini.unit)
        y: Math.round(7 * mini.unit)
        width: Math.round(9 * mini.unit)
        height: width
        radius: 2 * mini.unit
        color: mini.accent
    }
    Repeater {
        model: 4

        Item {
            required property int index

            x: Math.round(5 * mini.unit)
            y: Math.round((27 + index * 12) * mini.unit)
            width: mini.sideWidth - Math.round(10 * mini.unit)
            height: Math.round(9 * mini.unit)

            Rectangle {
                anchors.fill: parent
                visible: parent.index === 1
                radius: 2.5 * mini.unit
                color: mini.tones.hover
            }
            Rectangle {
                x: Math.round(4 * mini.unit)
                anchors.verticalCenter: parent.verticalCenter
                width: Math.round((parent.index === 1 ? 22 : 16 + parent.index * 3) * mini.unit)
                height: Math.max(2, Math.round(3 * mini.unit))
                radius: height / 2
                color: parent.index === 1 ? mini.tones.text : mini.tones.textDim
                opacity: parent.index === 1 ? 0.9 : 0.55
            }
        }
    }

    // Top bar
    Rectangle {
        x: mini.sideWidth + Math.round(10 * mini.unit)
        y: Math.round(5 * mini.unit)
        width: Math.round(64 * mini.unit)
        height: Math.round(8 * mini.unit)
        radius: 2.5 * mini.unit
        color: mini.tones.raised
    }

    // The page
    Rectangle {
        x: mini.sideWidth
        y: mini.barHeight
        width: parent.width - x + (mini.corner > 0 ? 0 : 8)
        height: parent.height - y + (mini.corner > 0 ? 0 : 8)
        topLeftRadius: 5 * mini.unit
        bottomRightRadius: mini.corner
        color: mini.tones.window
    }
    // The instance played last, wide, with its name and Play
    Cover {
        id: lead
        x: mini.sideWidth + Math.round(8 * mini.unit)
        y: mini.barHeight + Math.round(8 * mini.unit)
        width: mini.width - x - Math.round(8 * mini.unit)
        height: Math.round(50 * mini.unit)
        radius: 3 * mini.unit
        source: Scenes.picture(Scenes.names.indexOf("autumn-morning"))
        decodeSize: Qt.size(384, 216)
        scrim: 0.55

        Rectangle {
            x: Math.round(7 * mini.unit)
            y: parent.height - Math.round(24 * mini.unit)
            width: Math.round(46 * mini.unit)
            height: Math.max(3, Math.round(6 * mini.unit))
            radius: 1.5 * mini.unit
            color: Theme.onArt
        }
        Rectangle {
            x: Math.round(7 * mini.unit)
            y: parent.height - Math.round(14 * mini.unit)
            width: Math.round(24 * mini.unit)
            height: Math.round(9 * mini.unit)
            radius: 2.5 * mini.unit
            color: Theme.deepened(mini.accent)
        }
    }
    Row {
        id: cards
        x: lead.x
        y: lead.y + lead.height + Math.round(7 * mini.unit)
        spacing: Math.round(5 * mini.unit)

        readonly property real cardWidth: Math.floor((lead.width - spacing * 2) / 3)

        Repeater {
            model: ["cherry-spring", "river-dusk", "red-canyon"]

            Item {
                required property string modelData

                width: cards.cardWidth
                height: picture.height + Math.round(8 * mini.unit)

                Cover {
                    id: picture
                    width: parent.width
                    height: Math.round(width * 9 / 16)
                    radius: 2.5 * mini.unit
                    source: Scenes.picture(Scenes.names.indexOf(parent.modelData))
                    decodeSize: Qt.size(192, 108)
                }
                Rectangle {
                    y: picture.height + Math.round(4 * mini.unit)
                    width: Math.round(parent.width * 0.6)
                    height: Math.max(2, Math.round(3 * mini.unit))
                    radius: height / 2
                    color: mini.tones.text
                    opacity: 0.85
                }
            }
        }
    }
}
