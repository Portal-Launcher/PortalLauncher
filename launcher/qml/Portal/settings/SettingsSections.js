.pragma library

// The sections of the settings page, in the order the rail lists them. The page
// builds from this, and the command palette reads the same files to find a row
// before the page has ever been opened.
//
// The order follows what people come for, in groups the rail sets a little apart: Portal
// itself, how the game runs, where things are kept and come from, who you are and what you
// share, and what this copy is. estimate is the height of the section at the widest column
// with Advanced settings off, used until the section is built.

function all() {
    return [
        { key: "general", title: qsTr("General"), icon: "sliders-horizontal", group: 0, source: "SettingsPaneGeneral.qml", estimate: 1250 },
        { key: "appearance", title: qsTr("Appearance"), icon: "palette", group: 0, source: "SettingsPaneAppearance.qml", estimate: 1040 },
        { key: "shortcuts", title: qsTr("Shortcuts"), icon: "keyboard", group: 0, source: "SettingsPaneShortcuts.qml", estimate: 1482 },
        { key: "controller", title: qsTr("Controller"), icon: "gamepad-2", group: 0, source: "SettingsPaneController.qml", estimate: 900 },
        { key: "minecraft", title: qsTr("Minecraft"), icon: "pickaxe", group: 1, source: "SettingsPaneMinecraft.qml", estimate: 1162 },
        { key: "performance", title: qsTr("Performance"), icon: "gauge", group: 1, source: "SettingsPanePerformance.qml", estimate: 1363 },
        { key: "mods", title: qsTr("Mods and packs"), icon: "puzzle", group: 1, source: "SettingsPaneMods.qml", estimate: 900 },
        { key: "folders", title: qsTr("Folders"), icon: "folder-open", group: 2, source: "SettingsPaneFolders.qml", estimate: 700 },
        { key: "storage", title: qsTr("Storage"), icon: "hard-drive", group: 2, source: "SettingsPaneStorage.qml", estimate: 1024 },
        { key: "network", title: qsTr("Network"), icon: "globe", group: 2, source: "SettingsPaneNetwork.qml", estimate: 960 },
        { key: "portal", title: qsTr("Account"), icon: "user-round", group: 3, source: "SettingsPanePortal.qml", estimate: 1900 },
        { key: "sync", title: qsTr("Sync"), icon: "refresh-cw", group: 3, source: "SettingsPaneSync.qml", estimate: 600 },
        { key: "privacy", title: qsTr("Sharing and privacy"), icon: "shield", group: 3, source: "SettingsPanePrivacy.qml", estimate: 700 },
        { key: "experimental", title: qsTr("Experimental"), icon: "flask-conical", group: 4, source: "SettingsPaneExperimental.qml", estimate: 620 },
        { key: "about", title: qsTr("About"), icon: "info", group: 4, source: "SettingsPaneAbout.qml", estimate: 1301 }
    ]
}

// Where a link to a section that was joined with another goes now.
function now(key) {
    return key === "accounts" ? "portal" : key
}
