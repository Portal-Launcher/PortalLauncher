import QtQuick
import Portal
import Portal.Backend

// A person on Home: their Modrinth picture, or the head from their Minecraft
// skin when they have not set one. A letter is only the last resort while the
// head loads.
Avatar {
    skin: String(image).length === 0 && name.length > 0 ? Friends.skinFor(name) : ""
}
