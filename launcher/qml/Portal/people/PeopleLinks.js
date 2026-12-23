.pragma library

// Where else somebody can be found, and what they like to do. Each is an account its owner signed in to, and every address
// is put together here, from the name or from the account's number (`by: "ref"`), so a profile can never send anybody to a
// place of its owner's choosing.

const sites = {
    youtube: { name: "YouTube", by: "ref", is: /^UC[\w-]{22}$/, at: "https://www.youtube.com/channel/%1" },
    twitch: { name: "Twitch", is: /^\w{3,25}$/, at: "https://www.twitch.tv/%1" },
    tiktok: { name: "TikTok", is: /^[\w.]{2,24}$/, at: "https://www.tiktok.com/@%1" },
    instagram: { name: "Instagram", is: /^[\w.]{1,30}$/, at: "https://www.instagram.com/%1/" },
    x: { name: "X", is: /^\w{1,15}$/, at: "https://x.com/%1" },
    bluesky: { name: "Bluesky", is: /^[a-zA-Z0-9.-]{3,64}$/, at: "https://bsky.app/profile/%1" },
    discord: { name: "Discord", by: "ref", is: /^\d{15,21}$/, at: "https://discord.com/users/%1" },
    github: { name: "GitHub", is: /^[a-zA-Z0-9-]{1,39}$/, at: "https://github.com/%1" },
    modrinth: { name: "Modrinth", is: /^[\w.-]{1,40}$/, at: "https://modrinth.com/user/%1" }
}

function known(site) {
    return Object.prototype.hasOwnProperty.call(sites, site)
}
function siteName(site) {
    return known(site) ? sites[site].name : site
}

// Letters as somebody counts them: a smiley is one.
function letters(text) {
    return Array.from(text)
}

// [{ site, label, name, address }]; the address is empty where there is no page to open.
function shown(links) {
    const out = []
    for (const link of links || []) {
        if (!link || !known(link.site) || typeof link.name !== "string" || link.name.length === 0)
            continue
        const site = sites[link.site]
        const page = String((site.by === "ref" ? link.ref : link.name) || "")
        out.push({ site: link.site, label: site.name, name: link.name, address: site.is.test(page) ? site.at.replace("%1", encodeURIComponent(page)) : "" })
    }
    return out
}

const likes = [
    { key: "building", name: QT_TR_NOOP("Building"), inside: QT_TR_NOOP("building") },
    { key: "redstone", name: QT_TR_NOOP("Redstone"), inside: QT_TR_NOOP("redstone") },
    { key: "exploring", name: QT_TR_NOOP("Exploring"), inside: QT_TR_NOOP("exploring") },
    { key: "fighting", name: QT_TR_NOOP("Fighting"), inside: QT_TR_NOOP("fighting") },
    { key: "farming", name: QT_TR_NOOP("Farming"), inside: QT_TR_NOOP("farming") },
    { key: "speedrunning", name: QT_TR_NOOP("Speedrunning"), inside: QT_TR_NOOP("speedrunning") },
    { key: "modding", name: QT_TR_NOOP("Making mods"), inside: QT_TR_NOOP("making mods") },
    { key: "servers", name: QT_TR_NOOP("Running servers"), inside: QT_TR_NOOP("running servers") },
    { key: "roleplay", name: QT_TR_NOOP("Roleplay"), inside: QT_TR_NOOP("roleplay") },
    { key: "collecting", name: QT_TR_NOOP("Collecting"), inside: QT_TR_NOOP("collecting") }
]

function likeName(key) {
    const known = likes.find(l => l.key === key)
    return known ? qsTr(known.name) : ""
}

// "Into building, redstone and farming"
function likesLine(keys) {
    const said = (keys || []).map(key => likes.find(l => l.key === key)).filter(l => l !== undefined).map(l => qsTr(l.inside))
    if (said.length === 0)
        return ""
    if (said.length === 1)
        return qsTr("Into %1").arg(said[0])
    return qsTr("Into %1 and %2").arg(said.slice(0, -1).join(", ")).arg(said[said.length - 1])
}

// What was typed and not saved yet, by account. It stays while the launcher runs, also when the profile is closed.
const drafts = {}
function draft(id) {
    return drafts[id] || null
}
function keepDraft(id, what) {
    if (what)
        drafts[id] = what
    else
        delete drafts[id]
}
