.pragma library

// What the command palette can jump to besides instances: the settings
// sections and their main rows. Each entry opens the section that holds it.

function settingsEntries() {
    const sections = {
        general: qsTr("General"),
        appearance: qsTr("Appearance"),
        minecraft: qsTr("Minecraft"),
        performance: qsTr("Performance"),
        sync: qsTr("Sync"),
        portal: qsTr("Account"),
        storage: qsTr("Storage"),
        privacy: qsTr("Sharing and privacy"),
        shortcuts: qsTr("Shortcuts"),
        experimental: qsTr("Experimental"),
        about: qsTr("About")
    }
    const rows = [
        ["general", qsTr("Language")],
        ["general", qsTr("Update channel")],
        ["general", qsTr("Check for updates when Portal starts")],
        ["general", qsTr("Double-clicking an instance")],
        ["general", qsTr("Close Portal when the game starts")],
        ["general", qsTr("Instance folders")],
        ["appearance", qsTr("Theme")],
        ["appearance", qsTr("Accent color")],
        ["appearance", qsTr("Interface size")],
        ["appearance", qsTr("Reduce motion")],
        ["appearance", qsTr("Cover art")],
        ["appearance", qsTr("Card size")],
        ["minecraft", qsTr("Memory for the game")],
        ["minecraft", qsTr("Game window size")],
        ["minecraft", qsTr("Java")],
        ["minecraft", qsTr("Game log")],
        ["performance", qsTr("Runtime boost")],
        ["performance", qsTr("Launch cache")],
        ["sync", qsTr("Sync settings between instances")],
        ["sync", qsTr("What to sync")],
        ["sync", qsTr("Sync history")],
        ["portal", qsTr("Minecraft accounts")],
        ["portal", qsTr("Modrinth account")],
        ["storage", qsTr("Archive old instances")],
        ["storage", qsTr("Reclaim space from duplicate files")],
        ["storage", qsTr("Clear caches")],
        ["storage", qsTr("Backups to keep")],
        ["experimental", qsTr("Make everything smaller")],
        ["experimental", qsTr("Shrink old backups")],
        ["privacy", qsTr("Discord status")],
        ["privacy", qsTr("What friends can see")],
        ["privacy", qsTr("Sharing packs")]
    ]
    const out = []
    for (const key of Object.keys(sections))
        out.push({ title: sections[key], hint: qsTr("Settings"), section: key, text: sections[key] + " " + qsTr("settings") })
    for (const row of rows)
        out.push({ title: row[1], hint: qsTr("Settings, %1").arg(sections[row[0]]), section: row[0], text: row[1] + " " + sections[row[0]] })
    return out
}
