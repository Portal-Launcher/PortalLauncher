.pragma library

// The sections of the settings page, in the order the rail lists them. The page
// builds from this, and the command palette reads the same files to find a row
// before the page has ever been opened.
//
// The order follows what people come for: how Portal behaves, how it looks, how
// the game runs, then where things come from and go, then who you are and what
// you share. estimate is the height of the section at the widest column with
// Advanced settings off, used until the section is built.

function all() {
    return [
        { key: "general", title: qsTr("General"), icon: "sliders-horizontal", source: "SettingsPaneGeneral.qml", estimate: 1250 },
        { key: "appearance", title: qsTr("Appearance"), icon: "palette", source: "SettingsPaneAppearance.qml", estimate: 1040 },
        { key: "minecraft", title: qsTr("Minecraft"), icon: "pickaxe", source: "SettingsPaneMinecraft.qml", estimate: 1162 },
        { key: "performance", title: qsTr("Performance"), icon: "gauge", source: "SettingsPanePerformance.qml", estimate: 1363 },
        { key: "mods", title: qsTr("Mods and packs"), icon: "puzzle", source: "SettingsPaneMods.qml", estimate: 900 },
        { key: "folders", title: qsTr("Folders"), icon: "folder-open", source: "SettingsPaneFolders.qml", estimate: 700 },
        { key: "network", title: qsTr("Network"), icon: "globe", source: "SettingsPaneNetwork.qml", estimate: 760 },
        { key: "portal", title: qsTr("Account"), icon: "user-round", source: "SettingsPanePortal.qml", estimate: 1900 },
        { key: "sync", title: qsTr("Sync"), icon: "refresh-cw", source: "SettingsPaneSync.qml", estimate: 600 },
        { key: "storage", title: qsTr("Storage"), icon: "hard-drive", source: "SettingsPaneStorage.qml", estimate: 1024 },
        { key: "privacy", title: qsTr("Sharing and privacy"), icon: "shield", source: "SettingsPanePrivacy.qml", estimate: 700 },
        { key: "shortcuts", title: qsTr("Shortcuts"), icon: "keyboard", source: "SettingsPaneShortcuts.qml", estimate: 1482 },
        { key: "controller", title: qsTr("Controller"), icon: "gamepad-2", source: "SettingsPaneController.qml", estimate: 900 },
        { key: "about", title: qsTr("About"), icon: "info", source: "SettingsPaneAbout.qml", estimate: 1301 }
    ]
}

// Where a link to a section that was joined with another goes now.
function now(key) {
    return key === "accounts" ? "portal" : key
}
