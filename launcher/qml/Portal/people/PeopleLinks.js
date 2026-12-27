.pragma library

// Where else somebody can be found. Each is an account its owner signed in to, and every address
// is put together here, from the name or from the account's number (`by: "ref"`), so a profile can never send anybody to a
// place of its owner's choosing. The number is the better one, where a site has a page for it: a name given up can be
// somebody else's tomorrow.

const sites = {
    youtube: { name: "YouTube", by: "ref", is: /^UC[\w-]{22}$/, at: "https://www.youtube.com/channel/%1" },
    twitch: { name: "Twitch", is: /^\w{3,25}$/, at: "https://www.twitch.tv/%1" },
    tiktok: { name: "TikTok", is: /^[\w.]{2,24}$/, at: "https://www.tiktok.com/@%1" },
    instagram: { name: "Instagram", is: /^[\w.]{1,30}$/, at: "https://www.instagram.com/%1/" },
    x: { name: "X", by: "ref", is: /^\d{1,25}$/, at: "https://x.com/i/user/%1" },
    bluesky: { name: "Bluesky", by: "ref", is: /^did:(plc|web):[\w.-]{1,100}$/, at: "https://bsky.app/profile/%1" },
    discord: { name: "Discord", by: "ref", is: /^\d{15,21}$/, at: "https://discord.com/users/%1" },
    github: { name: "GitHub", is: /^[a-zA-Z0-9-]{1,39}$/, at: "https://github.com/%1" },
    modrinth: { name: "Modrinth", by: "ref", is: /^\w{1,16}$/, at: "https://modrinth.com/user/%1" }
}

function known(site) {
    return Object.prototype.hasOwnProperty.call(sites, site)
}
function siteName(site) {
    return known(site) ? sites[site].name : site
}

// The address of somebody's profile, to give to others. The number says who it is and never changes; the name behind it is
// there to be read, and an old one still leads to the same person. Whoever has no number (not on Portal, a profile that
// is closed to you, a service from before numbers) has the address by their Minecraft id, which works for everybody.
function profileAddress(id, name, number) {
    const site = "https://portallauncher.com/"
    if (!Number.isInteger(number) || number < 0)
        return site + "player/" + id
    return site + number + (name ? "/" + encodeURIComponent(name) : "")
}

// Letters as somebody counts them: a smiley is one.
function letters(text) {
    return Array.from(text)
}

// [{ site, label, name, address, title, verified }]; the address is empty where there is no page to open, and `title` is true for a
// YouTube channel that is known by its title alone, `verified` where the site itself says who that is. One without a number was typed, and is nobody's until they sign in.
function shown(links) {
    const out = []
    for (const link of links || []) {
        if (!link || !link.ref || !known(link.site) || typeof link.name !== "string" || link.name.length === 0)
            continue
        const site = sites[link.site]
        const page = String(site.by === "ref" ? link.ref : link.name)
        // what `is` lets through needs no escaping
        out.push({ site: link.site, label: site.name, name: link.name, address: site.is.test(page) ? site.at.replace("%1", page) : "",
                   title: link.site === "youtube" && link.name[0] !== "@", verified: link.verified === true })
    }
    return out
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
