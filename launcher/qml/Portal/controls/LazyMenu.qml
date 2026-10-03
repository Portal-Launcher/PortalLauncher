import QtQuick
import Portal

// A menu that is built when it is first needed, or in a quiet moment before
// that, rather than together with the page around it. A page that is made a
// piece at a time must not have a menu caught half built inside it, and most
// menus are never opened in a visit anyway.
//
//   LazyMenu {
//       id: sortMenu
//       menu: Menu { MenuItem { text: "Name" } }
//   }
//   onClicked: sortMenu.popup(button, 0, button.height + 6)
Item {
    id: lazy

    property Component menu
    // Build it in a quiet moment, so the first click does not pay for it.
    property bool prebuild: true

    // The menu itself, once it exists.
    property var built: null
    readonly property bool opened: built !== null && built.opened

    width: 0
    height: 0

    function build() {
        if (built === null && menu !== null)
            built = menu.createObject(lazy)
        return built
    }

    function popup(anchor, x, y) {
        const m = build()
        if (m)
            m.popup(anchor, x, y)
    }

    function close() {
        if (built !== null)
            built.close()
    }

    Timer {
        interval: 1200
        repeat: true
        running: lazy.prebuild && lazy.built === null
        onTriggered: {
            if (Pace.quiet(800))
                lazy.build()
        }
    }
}
