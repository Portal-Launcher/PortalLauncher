import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../friends/Social.js" as Social

// The player, standing in the light of their own skin's colours. No frame and no tools on show: it is the page's
// picture. It turns under the pointer, the stick and the arrow keys, and rests when nobody touches it.
Item {
    id: lit

    property var player: null
    property string name
    property color keyLight: Theme.accent
    property color fillLight: Theme.accent
    property var skinOn: null
    // Your own, from your account on this PC: there without asking anybody, and right after a change.
    property var ownSkin: null
    property bool free: false          // a low strip of a page, not its whole height
    property url capeFile
    property bool capePicked: false
    // Their first flight is being looked at: they show it.
    property bool wings: false
    // Where they stand. The floor and the light go on past that, under the words, and run out on their own.
    property real stand: width

    readonly property var wearing: ownSkin || (player ? player.wearing : ({}))
    readonly property bool hasSkin: (wearing.file || "").toString().length > 0
    readonly property url file: skinOn ? skinOn.file : hasSkin ? wearing.file : ""
    readonly property bool slim: skinOn ? skinOn.slim === true : wearing.slim === true
    readonly property url cape: capeFile.toString().length > 0 ? capeFile
                               : skinOn ? (skinOn.capeFile || "") : player && player.cape.file ? player.cape.file : ""

    // A cape is on the back, so the figure turns round to show it, and back again after.
    onCapePickedChanged: capePicked ? view.turnTo(204, 10) : view.resetView()
    onWingsChanged: if (!capePicked) wings ? view.turnTo(232, 12) : view.resetView()

    function padScroll(x, y) {
        view.turnBy(x * 3, -y * 1.5)
        return true
    }

    activeFocusOnTab: hasSkin
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("%1 in their skin").arg(name)
    Accessible.description: qsTr("Left and Right turn the figure.")
    Keys.onPressed: event => {
        if (Pad.active)
            return
        if (event.key === Qt.Key_Left)
            view.turnBy(-20, 0)
        else if (event.key === Qt.Key_Right)
            view.turnBy(20, 0)
        else if (event.key === Qt.Key_Home)
            view.resetView()
        else
            return
        event.accepted = true
    }

    // The light on the wall behind them.
    ProfileGlow {
        anchors.fill: parent
        anchors.topMargin: lit.free ? -40 : 0
        anchors.bottomMargin: lit.free ? -150 : 0
        free: lit.free
        keyLight: lit.keyLight
        fillLight: lit.fillLight
        stands: lit.stand / 2
    }

    SkinView {
        id: view
        objectName: "personFigure"
        anchors.fill: parent
        source: lit.file
        capeSource: lit.cape
        slim: lit.slim
        showElytra: lit.wings
        elytraSpread: lit.wings
        pose: "idle"
        turntable: false
        paused: Theme.reduceMotion || !Window.active
        restAfter: 2500
        attended: (over.hovered || Pad.within(lit)) && Window.active
        interactive: true
        floor: true
        // The head is where the name is. The floor may run out of the window on the left: the player is what counts.
        insetTop: lit.free ? 70 : 78
        insetBottom: lit.free ? 30 : 14
        insetLeft: -spill
        insetRight: lit.width - lit.stand - spillRight
        // Open wings stay off the words. The far one may run a little out of the window: the player stays large.
        property real spill: lit.free ? 0 : lit.wings ? 236 : 110
        property real spillRight: lit.free ? 0 : lit.wings ? 90 : 110
        Behavior on spill { enabled: !Theme.reduceMotion; NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }
        Behavior on spillRight { enabled: !Theme.reduceMotion; NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }
        // The words are on their right, and so is the light: it is on the face.
        keyRight: true
        yaw: 26
        pitch: 7
        homeYaw: 26
        homePitch: 7
        maximumZoom: 2.5
        wingColor: Theme.mix(Theme.accent, Theme.inkPale, 0.62)
        floorColor: Theme.dark ? Theme.mix(Theme.surface, lit.fillLight, 0.12) : Theme.mix(Theme.mix(Theme.window, lit.fillLight, 0.12), Theme.text, 0.05)
        shadowColor: Theme.alpha(Theme.dark ? Theme.obsidian : Theme.mix(Theme.obsidian, lit.fillLight, 0.3), Theme.dark ? 0.72 : 0.32)
        rimColor: Theme.dark ? lit.keyLight : Theme.surface
        glowColor: Theme.mix(Theme.onArt, lit.keyLight, 0.4)
        placeholderColor: Theme.dark ? Theme.mix(Theme.mix(Theme.raised, Theme.text, 0.22), lit.keyLight, 0.34)
                                     : Theme.mix(Theme.mix(Theme.pressed, Theme.textDim, 0.25), lit.keyLight, 0.3)
        fadeDuration: Theme.reduceMotion ? 0 : 440
        lookEnabled: false

        HoverHandler {
            id: over
            cursorShape: view.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        }
    }

    // What is on the figure when that is not what they wear now.
    Rectangle {
        visible: lit.skinOn !== null
        x: Math.round((lit.stand - width) / 2)
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        width: past.implicitWidth + 20
        height: 26
        radius: Theme.radiusSm
        color: Theme.alpha(Theme.window, 0.86)

        Label {
            id: past
            anchors.centerIn: parent
            text: lit.skinOn ? qsTr("Worn until %1").arg(Social.day(lit.skinOn.last)) : ""
            role: "small"
        }
    }
    FocusRing {
        visible: lit.activeFocus
        anchors.margins: 6
        anchors.rightMargin: lit.width - lit.stand + 6
        ringRadius: Theme.radiusLg
    }
}
