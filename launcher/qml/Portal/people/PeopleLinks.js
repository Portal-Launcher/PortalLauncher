.pragma library

// Where else somebody can be found, and what they like to do. Only names on sites Portal knows are kept: every address is
// put together here, so a profile can never send anybody to a place of its owner's choosing.

const sites = {
    youtube: { name: "YouTube", is: /^[\w.-]{3,30}$/, at: "https://www.youtube.com/@%1" },
    twitch: { name: "Twitch", is: /^\w{3,25}$/, at: "https://www.twitch.tv/%1" },
    tiktok: { name: "TikTok", is: /^[\w.]{2,24}$/, at: "https://www.tiktok.com/@%1" },
    instagram: { name: "Instagram", is: /^[\w.]{1,30}$/, at: "https://www.instagram.com/%1/" },
    x: { name: "X", is: /^\w{1,15}$/, at: "https://x.com/%1" },
    bluesky: { name: "Bluesky", is: /^[a-zA-Z0-9.-]{3,64}$/, at: "https://bsky.app/profile/%1" },
    discord: { name: "Discord", is: /^[a-z0-9._]{2,32}$/, at: "" },
    github: { name: "GitHub", is: /^[a-zA-Z0-9-]{1,39}$/, at: "https://github.com/%1" },
    modrinth: { name: "Modrinth", is: /^[\w.-]{1,40}$/, at: "https://modrinth.com/user/%1" },
    curseforge: { name: "CurseForge", is: /^[\w-]{1,40}$/, at: "https://www.curseforge.com/members/%1" },
    planetminecraft: { name: "Planet Minecraft", is: /^[\w-]{1,40}$/, at: "https://www.planetminecraft.com/member/%1/" }
}
const siteOptions = Object.keys(sites).map(key => ({ value: key, label: sites[key].name }))

function good(site, name) {
    return typeof name === "string" && Object.prototype.hasOwnProperty.call(sites, site) && sites[site].is.test(name)
}

// Letters as somebody counts them: a smiley is one.
function letters(text) {
    return Array.from(text)
}

// Pages of these sites that stand where a name could.
const nobody = /^(about|explore|hashtag|home|i|login|p|reel|reels|search|settings|share|shorts|stories|tv|watch)$/i

// What was typed: null when it is no address, { site, name } for the address of somebody's page on one of those sites, and
// {} for any other address. Only the page itself counts: a channel by its number, a post or a mod has no name.
function inAddress(typed) {
    const parts = /^(?:https?:\/\/)?(?:www\.|m\.)?([\w-]+(?:\.[\w-]+)+)\/([^?#\s]+)/i.exec(typed.trim())
    if (!parts)
        return null
    const host = parts[1].toLowerCase().replace(/^twitter\.com$/, "x.com")
    const theirs = parts[2].split("/").filter(step => step.length > 0)
    for (const site of Object.keys(sites)) {
        const ours = /^https:\/\/(?:www\.)?([^/]+)\/(.+)$/.exec(sites[site].at)
        if (!ours || ours[1] !== host)
            continue
        // It has to look as the address made here does. The tabs of a page may follow the name.
        const steps = ours[2].split("/").filter(step => step.length > 0)
        const at = steps.findIndex(step => step.indexOf("%1") >= 0)
        const name = (theirs[at] || "").replace(/^@/, "")
        const whole = steps.every((step, i) => i === at ? step[0] !== "@" || (theirs[i] || "")[0] === "@" : step === theirs[i])
        return whole && theirs.length <= steps.length + 1 && !nobody.test(name) && good(site, name) ? { site: site, name: name } : {}
    }
    return {}
}

// [{ site, label, name, address }]; the address is empty where there is no page to open.
function shown(links) {
    const out = []
    for (const link of links || []) {
        if (link && good(link.site, link.name))
            out.push({ site: link.site, label: sites[link.site].name, name: link.name, address: sites[link.site].at.replace("%1", encodeURIComponent(link.name)) })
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
