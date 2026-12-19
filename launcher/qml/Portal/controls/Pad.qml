pragma Singleton
import QtQuick

// What a page needs to know to work as well with a controller as with a mouse. The shell
// keeps it up to date (see shell/PadNav.qml); pages only read it.
//
//   Pad.within(card)     the controller is in use and on the card or inside it. Whatever a
//                        card shows only under the pointer shows then too.
//   padArrows: true      on a list or a grid that moves between its own rows with the arrow
//                        keys (and lets them go at its ends): the controller's pad goes to it
//                        first. Without it the pad moves to whatever is nearest that way.
//   padFocus()           on a page: puts the keyboard where a controller arriving on it should
//                        start, true when it did (a sheet open over the page).
//   padSkip: true        on something Tab stops at that the pad should step over, such as a
//                        web page read with the right stick.
//   Pad.active           a controller was the last thing used: the pointer is hidden and
//                        nothing should wait for it.
//
// A page can also take some of the controller for itself by giving any item on the way up
// from the focused one a function of these names, each returning true when it used it:
//
//   padScroll(x, y)      the right stick, -1 to 1 each way, every frame it leans (the skin
//                        turns, a picture pans). Otherwise it scrolls the nearest list.
//   padShoulder(step)    LB (-1) and RB (1). Otherwise they move between the page's tabs.
QtObject {
    // The item that has the keyboard.
    property Item focusItem: null
    property bool active: false
    // Steam's controller interface started Portal (Big Picture, or a Deck's Game Mode).
    property bool bigScreen: false

    function within(item) {
        // Only while the controller is what is used: a click gives buttons the keyboard too.
        if (!active)
            return false
        for (let p = focusItem; p; p = p.parent) {
            if (p === item)
                return true
        }
        return false
    }
}
