import QtQuick
import Portal

// One view of a badge out of its strip of pictures: 48 of them in rows of eight, once round. `turn` is in turns, 0 the
// front. Next to a name the small strip is enough; `fine` takes the large one, which is let go again with the view.
Item {
    id: view

    property string badge
    property bool known: true
    property bool fine: false
    // Read ahead, while the pointer is on the small one.
    property bool soon: false
    readonly property bool ready: large.status === Image.Ready
    property real turn: 0
    readonly property int count: 48
    readonly property int across: 8
    // Between two views both are shown, the later one over the earlier by how far it has come.
    readonly property real place: ((turn * count) % count + count) % count
    readonly property int step: (fine ? Math.floor(place + 0.02) : Math.round(place)) % count
    readonly property real toNext: Math.max(0, place - Math.floor(place + 0.02))
    readonly property string strips: known ? "../images/badges/" + badge : ""

    clip: true

    component Strip: Image {
        property int at: view.step
        // The whole strip, moved so that one picture is under the window. Decoded once and shared by every size.
        width: view.width * view.across
        height: view.height * (view.count / view.across)
        x: -(at % view.across) * view.width
        y: -Math.floor(at / view.across) * view.height
        asynchronous: true
        smooth: true
    }
    Strip {
        // What is there at once, while the large one is read.
        visible: view.known && !(view.fine && large.status === Image.Ready)
        source: view.strips ? view.strips + ".webp" : ""
        mipmap: true
    }
    Strip {
        id: large
        visible: view.fine && status === Image.Ready
        source: (view.fine || view.soon) && view.strips ? view.strips + "-large.webp" : ""
    }
    Strip {
        // The same picture again: the one after, coming in.
        visible: large.visible && opacity > 0.02
        source: visible || large.visible ? large.source : ""
        at: (view.step + 1) % view.count
        opacity: view.toNext
    }
    Icon {
        anchors.centerIn: parent
        visible: !view.known
        name: "award"
        size: view.width * 0.6
        color: Theme.accentText
    }
}
