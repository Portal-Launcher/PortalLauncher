import QtQuick
import Portal
import Portal.Backend

// What the shell loads while Setup.needed is true. For a first run that is the
// setup flow, which covers the window; for "bring in from another launcher" it
// is the import panel in a dialog, with the shell still visible behind it.
FocusScope {
    id: host

    objectName: "onboardingFlow"
    focus: true

    readonly property bool importOnly: Setup.variant === "import"

    // Ctrl+K on the last screen of setup opens the real palette; setup steps aside for it.
    function paletteOpened() {
        if (inner.item && typeof inner.item.paletteOpened === "function")
            inner.item.paletteOpened()
    }

    // Scripted runs.
    function lab(c) {
        if (inner.item)
            inner.item.lab(c)
    }

    Loader {
        id: inner
        anchors.fill: parent
        focus: true
        source: host.importOnly ? "ImportDialog.qml" : "SetupFlow.qml"
        onLoaded: item.forceActiveFocus()
    }
}
