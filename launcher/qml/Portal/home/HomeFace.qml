import QtQuick
import Portal
import Portal.Backend

// A person on Home: their Modrinth picture, or the head from their Minecraft
// skin when they have not set one. A letter is only the last resort while the
// head loads.
Avatar {
    // Friends is a separate backend; without it there is no skin to look up.
    skin: String(image).length === 0 && name.length > 0 && App.pages.indexOf("friends") >= 0 ? Friends.skinFor(name) : ""
}
