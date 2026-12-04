import QtQuick
import QtQuick.Effects
import Portal

// A small live view of the app: the real sidebar, top bar and Library page,
// laid out at full size and shown scaled down. Because it is the real thing,
// appearance choices show up in it as they are made. The full-size copy is
// hidden by the picture taken of it and is not enabled, so it takes no input,
// never holds keyboard focus and is skipped by Tab. It may not simply be
// invisible: what becomes visible inside an invisible item (the cards of
// instances that have just come in) is never drawn into the picture.
Item {
    id: preview

    readonly property real designWidth: 1180
    readonly property real designHeight: 740

    implicitWidth: 590
    implicitHeight: implicitWidth * designHeight / designWidth

    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Preview of the library with this appearance")

    Item {
        id: world
        width: preview.designWidth
        height: preview.designHeight
        enabled: false

        Rectangle {
            anchors.fill: parent
            color: Theme.sunken
        }
        Sidebar {
            id: side
            height: parent.height
            current: "library"
        }
        TopBar {
            id: bar
            anchors.left: side.right
            anchors.right: parent.right
        }
        Item {
            anchors.left: side.right
            anchors.top: bar.bottom
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            clip: true

            Rectangle {
                width: parent.width + 24
                height: parent.height + 24
                topLeftRadius: 14
                color: Theme.window
                border.width: 1
                border.color: Theme.line
            }
            LibraryPage {
                anchors.fill: parent
                anchors.leftMargin: 1
                anchors.topMargin: 1
            }
        }
    }

    ShaderEffectSource {
        id: shot
        sourceItem: world
        hideSource: true
        live: true
        smooth: true
        mipmap: true
        visible: false
    }

    RectangularShadow {
        anchors.fill: parent
        offset.y: 18
        radius: Theme.radiusLg
        blur: 48
        color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.2)
    }

    // The cover shader gives the scaled copy its rounded corners.
    ShaderEffect {
        anchors.fill: parent

        property variant source: shot
        property real zoom: 1
        property real scrim: 0
        property real scrimFrom: 0
        property real scrimTo: 1
        property color scrimTone: "black"
        property real dim: 0
        property vector2d size: Qt.vector2d(width, height)
        property vector2d crop: Qt.vector2d(1, 1)
        property vector4d radii: Qt.vector4d(Theme.radiusLg, Theme.radiusLg, Theme.radiusLg, Theme.radiusLg)

        fragmentShader: "../shaders/cover.frag.qsb"
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: "transparent"
        border.width: 1
        border.color: Theme.lineStrong
    }
}
