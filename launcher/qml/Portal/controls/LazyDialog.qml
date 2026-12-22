import QtQuick

// A dialog that is built when it is first opened, and not with the page around it: most are never opened in a visit.
//
//   LazyDialog {
//       id: removeAsk
//       dialog: Dialog { id: removeDialog; title: "Remove it?" }
//   }
//   onClicked: removeAsk.open()
Item {
    id: lazy

    property Component dialog

    // The dialog itself, once it exists.
    property var built: null
    readonly property bool opened: built !== null && built.opened

    width: 0
    height: 0

    // For what has to be said to it before it opens.
    function build() {
        if (built === null && dialog !== null)
            built = dialog.createObject(lazy)
        return built
    }
    function open() {
        const d = build()
        if (d)
            d.open()
    }
    function close() {
        if (built !== null)
            built.close()
    }
}
