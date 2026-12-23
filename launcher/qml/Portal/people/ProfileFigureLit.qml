import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../friends/Social.js" as Social

// The player from the knees up, in the light of their own skin's colours. No frame and no tools on show: they stand in
// the picture of the page. The figure turns under the pointer, the stick and the arrow keys, and rests when nobody
// touches it.
Item {
    id: lit

    property var player: null
    property string name
    property color keyLight: Theme.accent
    property color fillLight: Theme.accent
    property var skinOn: null
    // Your own, from your account on this PC: there without asking anybody, and right after a change.
    property var ownSkin: null
    property url capeFile
    property bool capePicked: false
    // Their first flight is being looked at: the wings open behind them, and they go on looking at you.
    property bool wings: false

    readonly property var wearing: ownSkin || (player ? player.wearing : ({}))
    readonly property bool hasSkin: (wearing.file || "").toString().length > 0
    readonly property url file: skinOn ? skinOn.file : hasSkin ? wearing.file : ""
    readonly property bool slim: skinOn ? skinOn.slim === true : wearing.slim === true
    readonly property url cape: capeFile.toString().length > 0 ? capeFile
                               : skinOn ? (skinOn.capeFile || "") : player && player.cape.file ? player.cape.file : ""

    // A cape is on the back, so the figure turns round to show it, and back again after.
    onCapePickedChanged: capePicked ? view.turnTo(156, 10) : view.resetView()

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
        floor: false
        // The head is at the top and the feet are far below the picture: near enough to know a face.
        insetTop: 6
        insetBottom: -Math.round(height * 0.52)
        insetLeft: -reachOut
        insetRight: -reachOut
        // With their wings open they step back a little, so both wings are in it.
        property real reachOut: lit.wings ? 10 : 90
        Behavior on reachOut { enabled: !Theme.reduceMotion; NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }
        // They look towards the words on their left, and the light comes from there: it is on the face.
        keyRight: false
        yaw: -24
        pitch: 5
        homeYaw: -24
        homePitch: 5
        maximumZoom: 2.5
        wingColor: Theme.mix(Theme.accent, Theme.inkPale, 0.8)
        rimColor: lit.keyLight
        glowColor: Theme.mix(Theme.onArt, lit.keyLight, 0.4)
        placeholderColor: Theme.mix(Theme.mix(Theme.inkPale, Theme.obsidian, 0.6), lit.keyLight, 0.3)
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
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 52
        width: past.implicitWidth + 20
        height: 26
        radius: Theme.radiusSm
        color: Theme.artPlateDown

        Label {
            id: past
            anchors.centerIn: parent
            text: lit.skinOn ? qsTr("Worn until %1").arg(Social.day(lit.skinOn.last)) : ""
            role: "small"
            color: Theme.onArt
        }
    }
    FocusRing {
        visible: lit.activeFocus
        anchors.margins: 6
        ringRadius: Theme.radiusLg
    }
}
