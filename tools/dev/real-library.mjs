// SPDX-License-Identifier: GPL-3.0-only
// Makes a fixture look like the Portal of somebody who plays: real modpacks with their own names, icons, pictures,
// versions and mod lists, written down the way a download writes them, in place of the made-up ones.
//
//   node tools/dev/real-library.mjs <fixture>            what is made up becomes real; worlds and hours stay
//   node tools/dev/real-library.mjs <fixture> --add 8    and that many more packs, played now and then
//
// run-ui-script.ps1 does this by itself, once per fixture; -Plain leaves the made-up names. The packs' names and
// pictures belong to their makers: they are fetched from Modrinth's public pages when needed, kept in the temp folder
// for a week, and never go into the repository. Without a connection the last copy is used; without one the
// fixture stays as it was.
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import zlib from 'node:zlib'
import crypto from 'node:crypto'
import { execFileSync } from 'node:child_process'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const args = process.argv.slice(2)
const root = args[0] ? path.resolve(args[0]) : ''
const extra = args.includes('--add') ? Math.max(0, parseInt(args[args.indexOf('--add') + 1], 10) || 0) : 0
if (!root || !fs.existsSync(path.join(root, '.portal-fixture'))) throw new Error('not a fixture made by make-fixture.ps1: ' + root)
const instances = path.join(root, 'instances')
const marker = path.join(root, '.portal-real')

// ---- Modrinth, with a week's memory
const cache = path.join(os.tmpdir(), 'portal-lab-library')
fs.mkdirSync(cache, { recursive: true })
const sha1 = data => crypto.createHash('sha1').update(data).digest('hex')
async function fetched(url) {
    const file = path.join(cache, sha1(url))
    const there = fs.existsSync(file)
    if (there && Date.now() - fs.statSync(file).mtimeMs < 7 * 864e5) return fs.readFileSync(file)
    try {
        const reply = await fetch(url, { headers: { 'User-Agent': 'lab-fixture/1.0' }, signal: AbortSignal.timeout(20000) })
        if (!reply.ok) throw new Error('HTTP ' + reply.status)
        const body = Buffer.from(await reply.arrayBuffer())
        // Two runs side by side must not read half of each other's file.
        const part = `${file}.${process.pid}`
        fs.writeFileSync(part, body)
        fs.renameSync(part, file)
        return body
    } catch (error) {
        if (there) return fs.readFileSync(file)
        throw new Error(`${url}: ${error.message}`)
    }
}
const api = async (what, query) => JSON.parse(await fetched(`https://api.modrinth.com/v2/${what}?${new URLSearchParams(query)}`))
const byIds = async (what, ids) => {
    const parts = []
    for (let i = 0; i < ids.length; i += 100) parts.push(api(what, { ids: JSON.stringify(ids.slice(i, i + 100)) }))
    return (await Promise.all(parts)).flat()
}
async function pooled(list, most, job) {
    const left = [...list]
    await Promise.all(Array.from({ length: most }, async () => { while (left.length) await job(left.shift()) }))
}

// ---- what a made-up instance becomes
// The six of stats-fixture.ps1 keep what their worlds are about: Create, Cobblemon, a 1.12 pack.
const known = {
    'stats-create': 't1tOiUHZ', 'stats-cobble': '5FFgwNNP', 'stats-atm': 'EGs3lC8D', 'stats-legacy': 'ougHSXcz', 'stats-fresh': '1KVo5zza',
    'homes-server': '6HvKwSky',
}
// Not packs, and people do have these: they get a name a person gives.
const own = { 'stats-vanilla': 'Survival', 'homes-hardcore': 'Hardcore' }
// What a player who likes a bit of everything has, in the order it is given out.
const taste = ['EGs3lC8D', '5FFgwNNP', '6HvKwSky', '1KVo5zza', '4BV47HRn', 'i4XHCd7Q', 'Jkb29YJU', 't1tOiUHZ', '5rDdTb9b', 'yiYYuulE', '7zBMp9RO', 'ougHSXcz']

const dirs = fs.existsSync(instances) ? fs.readdirSync(instances, { withFileTypes: true }).filter(e => e.isDirectory() && fs.existsSync(path.join(instances, e.name, 'instance.cfg'))).map(e => e.name) : []
// One that friends-fixture.ps1 made a shared pack of stays what it is.
const made = dirs.filter(id => /^gen-\d+$/.test(id) && !/^ManagedPack=true/m.test(fs.readFileSync(path.join(instances, id, 'instance.cfg'), 'utf8'))).sort()
const day = 864e5, now = Date.now()
let seed = 5
const rnd = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296 }

const cfgOf = id => path.join(instances, id, 'instance.cfg')
function setValues(id, values) {
    let text = fs.readFileSync(cfgOf(id), 'utf8').replace(/\r\n/g, '\n').trimEnd()
    for (const [key, value] of Object.entries(values)) {
        const line = `${key}=${value}`
        const rx = new RegExp(`^${key}=.*$`, 'm')
        text = rx.test(text) ? text.replace(rx, () => line) : `${text}\n${line}`
    }
    fs.writeFileSync(cfgOf(id), text + '\n')
}
const quoted = text => '"' + text.replace(/\\/g, '\\\\').replace(/"/g, '\\"') + '"'
const gameDir = id => ['minecraft', '.minecraft'].map(n => path.join(instances, id, n)).find(p => fs.existsSync(p)) || path.join(instances, id, 'minecraft')

const loaders = {
    fabric: { uid: 'net.fabricmc.fabric-loader', name: 'Fabric Loader', version: () => '0.18.4' },
    quilt: { uid: 'org.quiltmc.quilt-loader', name: 'Quilt Loader', version: () => '0.29.2' },
    forge: { uid: 'net.minecraftforge', name: 'Forge', version: mc => ({ '1.12.2': '14.23.5.2860', '1.19.2': '43.4.0', '1.20.1': '47.4.10' })[mc] || '47.4.10' },
    neoforge: { uid: 'net.neoforged', name: 'NeoForge', version: mc => (mc === '1.21.1' ? '21.1.211' : mc.replace(/^1\./, '') + '.1') },
}
function writeComponents(id, mc, loader) {
    const components = [{ cachedName: 'Minecraft', cachedVersion: mc, important: true, uid: 'net.minecraft', version: mc }]
    const l = loaders[loader]
    if (l) components.push({ cachedName: l.name, cachedVersion: l.version(mc), uid: l.uid, version: l.version(mc) })
    fs.writeFileSync(path.join(instances, id, 'mmc-pack.json'), JSON.stringify({ components, formatVersion: 1 }, null, 4) + '\n')
}

// Width and height from the first bytes of a picture; nothing for one this does not know.
function sizeOf(b) {
    if (b.length > 24 && b.readUInt32BE(0) === 0x89504e47) return [b.readUInt32BE(16), b.readUInt32BE(20)]
    if (b.length > 30 && b.toString('latin1', 0, 4) === 'RIFF') {
        const kind = b.toString('latin1', 12, 16)
        if (kind === 'VP8X') return [b.readUIntLE(24, 3) + 1, b.readUIntLE(27, 3) + 1]
        if (kind === 'VP8L') { const n = b.readUInt32LE(21); return [(n & 0x3fff) + 1, ((n >>> 14) & 0x3fff) + 1] }
        if (kind === 'VP8 ') return [b.readUInt16LE(26) & 0x3fff, b.readUInt16LE(28) & 0x3fff]
    }
    if (b.length > 4 && b[0] === 0xff && b[1] === 0xd8) {
        for (let i = 2; i + 9 < b.length && b[i] === 0xff; i += 2 + b.readUInt16BE(i + 2))
            if (b[i + 1] >= 0xc0 && b[i + 1] <= 0xcf && ![0xc4, 0xc8, 0xcc].includes(b[i + 1])) return [b.readUInt16BE(i + 7), b.readUInt16BE(i + 5)]
    }
    return null
}

function jar(entries) {
    const local = [], central = []
    let at = 0
    for (const [name, data] of entries) {
        const n = Buffer.from(name), h = Buffer.alloc(30), c = Buffer.alloc(46), crc = zlib.crc32(data)
        h.writeUInt32LE(0x04034b50, 0); h.writeUInt16LE(20, 4); h.writeUInt32LE(crc, 14); h.writeUInt32LE(data.length, 18); h.writeUInt32LE(data.length, 22); h.writeUInt16LE(n.length, 26)
        c.writeUInt32LE(0x02014b50, 0); c.writeUInt16LE(20, 4); c.writeUInt16LE(20, 6); c.writeUInt32LE(crc, 16); c.writeUInt32LE(data.length, 20); c.writeUInt32LE(data.length, 24); c.writeUInt16LE(n.length, 28); c.writeUInt32LE(at, 42)
        local.push(h, n, data); central.push(c, n)
        at += 30 + n.length + data.length
    }
    const dir = Buffer.concat(central), end = Buffer.alloc(22)
    end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(entries.length, 8); end.writeUInt16LE(entries.length, 10); end.writeUInt32LE(dir.length, 12); end.writeUInt32LE(at, 16)
    return Buffer.concat([...local, dir, end])
}

// ---- go
const need = [...new Set([...Object.entries(known).filter(([id]) => dirs.includes(id)).map(([, p]) => p), ...taste])]
const wanted = made.length + extra
const hits = []
for (let offset = 0; offset < 400 && hits.length < wanted + 20; offset += 100) {
    const page = await api('search', { limit: 100, offset, index: 'downloads', facets: '[["project_type:modpack"]]' })
    hits.push(...page.hits.map(h => h.project_id))
    if (page.hits.length < 100) break
}
const projects = new Map((await byIds('projects', [...new Set([...need, ...hits])])).map(p => [p.id, p]))
// What the lab shows is English, and a pack made for another launcher or for a phone is not one of ours.
const fits = p => p && p.icon_url && p.versions.length && /^[\x20-\x7e\u2019]+$/.test(p.title) && !/lunar|mobile|servidor/i.test(p.title)
const newest = new Map((await byIds('versions', [...projects.values()].filter(fits).map(p => p.versions[p.versions.length - 1]))).map(v => [v.project_id, v]))
const usable = id => fits(projects.get(id)) && newest.has(id) && loaders[newest.get(id).loaders.find(l => loaders[l])]

const used = new Set(Object.entries(known).filter(([id]) => dirs.includes(id)).map(([, p]) => p))
const queue = [...taste, ...hits].filter((id, i, all) => all.indexOf(id) === i && !used.has(id) && usable(id))
const plan = Object.entries(known).filter(([id, p]) => dirs.includes(id) && usable(p)).map(([id, p]) => [id, p])
for (const id of made) { if (!queue.length) break; plan.push([id, queue.shift()]) }
for (let i = 0; i < extra && queue.length; i++) {
    const id = 'real-' + String(i + 1).padStart(2, '0')
    fs.mkdirSync(path.join(instances, id, 'minecraft'), { recursive: true })
    const last = now - (2 + i * 6 + rnd() * 5) * day
    fs.writeFileSync(cfgOf(id), `[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname=x\niconKey=default\nlastLaunchTime=${Math.round(last)}\ntotalTimePlayed=${Math.round((2 + rnd() * 60 / (1 + i / 3)) * 3600)}\n`)
    plan.push([id, queue.shift()])
}

const storeFile = path.join(root, 'portal-library.json')
const store = fs.existsSync(storeFile) ? JSON.parse(fs.readFileSync(storeFile, 'utf8')) : { version: 1 }
store.misc ||= {}
const pictures = path.join(root, 'cache', 'discover-images')
fs.mkdirSync(pictures, { recursive: true })
fs.mkdirSync(path.join(root, 'icons'), { recursive: true })

const facts = new Map()  // instance -> { mc, loader }
await pooled(plan, 8, async ([id, projectId]) => {
    const p = projects.get(projectId), v = newest.get(projectId)
    const mc = v.game_versions[v.game_versions.length - 1], loader = v.loaders.find(l => loaders[l])
    facts.set(id, { mc, loader })
    writeComponents(id, mc, loader)
    // The icon the way an install keeps it: under the pack's name, in the icons folder.
    const icon = await fetched(p.icon_url)
    const key = `Modrinth_${p.title.replace(/[\\/:*?"<>|]/g, '')}_Icon`
    fs.writeFileSync(path.join(root, 'icons', key + (path.extname(new URL(p.icon_url).pathname) || '.png')), icon)
    setValues(id, {
        name: quoted(p.title), iconKey: quoted(key), ManagedPack: 'true', ManagedPackType: 'modrinth', ManagedPackID: projectId,
        ManagedPackName: quoted(p.title), ManagedPackVersionID: v.id, ManagedPackVersionName: quoted(v.version_number),
    })
    // The pack's own picture and words, already looked up (PackArt), so the first screen is whole.
    const gallery = p.gallery.find(g => g.featured) || p.gallery.find(g => !/roadmap|changelog|discord|server|hosting/i.test(`${g.title} ${g.description}`)) || p.gallery[0]
    const url = gallery ? gallery.url : p.icon_url
    const body = gallery ? await fetched(url).catch(() => null) : icon
    const size = body && sizeOf(body)
    if (!size) return
    fs.writeFileSync(path.join(pictures, sha1(url)), body)
    store.misc[`packArtwork:modrinth:${projectId}`] = {
        at: now, url, title: p.title, summary: p.description, page: `https://modrinth.com/modpack/${p.slug}`, icon: p.raw_icon_url || p.icon_url,
        ...(gallery ? {} : { logo: true }), w: size[0], h: size[1],
    }
})
for (const [id, name] of Object.entries(own)) if (dirs.includes(id)) setValues(id, { name: quoted(name) })
fs.writeFileSync(storeFile, JSON.stringify(store))

// ---- the packs somebody would open: the mods they really have, and pictures taken in them
const lastPlayed = id => Number((fs.readFileSync(cfgOf(id), 'utf8').match(/^lastLaunchTime=(\d+)/m) || [])[1] || 0)
const opened = plan.map(([id, p]) => ({ id, p, at: lastPlayed(id) })).sort((a, b) => b.at - a.at).slice(0, 5)
const modIds = [...new Set(opened.flatMap(({ p }) => newest.get(p).dependencies.map(d => d.project_id).filter(Boolean).slice(0, 220)))]
const mods = new Map((await byIds('projects', modIds)).map(m => [m.id, m]))
const files = new Map((await byIds('versions', [...new Set(opened.flatMap(({ p }) => newest.get(p).dependencies.map(d => d.version_id).filter(Boolean).slice(0, 220)))])).map(v => [v.id, v]))
let modCount = 0
// A mod's jar holds its picture. Sixteen at a time: some hundreds of small files the first time, none after.
const faces = new Map()
await pooled(modIds.filter(id => mods.get(id)?.icon_url), 16, async id => { const b = await fetched(mods.get(id).icon_url).catch(() => null); if (b && b.length < 400000) faces.set(id, b) })
for (const { id, p } of opened) {
    const { mc, loader } = facts.get(id), game = gameDir(id), dir = path.join(game, 'mods')
    fs.mkdirSync(path.join(dir, '.index'), { recursive: true })
    // Only what a fixture script put there.
    for (const f of fs.readdirSync(dir)) if (f.endsWith('.jar') && fs.statSync(path.join(dir, f)).size < 200) fs.rmSync(path.join(dir, f))
    for (const d of newest.get(p).dependencies.slice(0, 220)) {
        const m = mods.get(d.project_id), v = files.get(d.version_id)
        if (!m || !v || m.project_type !== 'mod') continue
        const file = v.files.find(f => f.primary) || v.files[0]
        if (!file || !file.filename.endsWith('.jar')) continue
        const modId = m.slug.replace(/[^a-z0-9_-]/g, '_')
        const face = faces.get(m.id)
        const about = loader === 'fabric' || loader === 'quilt'
            ? ['fabric.mod.json', JSON.stringify({ schemaVersion: 1, id: modId, version: v.version_number, name: m.title, description: m.description, environment: '*', ...(face ? { icon: 'icon.png' } : {}) })]
            : [loader === 'neoforge' ? 'META-INF/neoforge.mods.toml' : 'META-INF/mods.toml', `modLoader="javafml"\nloaderVersion="[1,)"\nlicense="${m.license?.id || 'ARR'}"\n[[mods]]\nmodId="${modId.replace(/-/g, '_')}"\nversion="${v.version_number.replace(/"/g, '')}"\ndisplayName=${JSON.stringify(m.title)}\ndescription=${JSON.stringify(m.description)}\n${face ? 'logoFile="icon.png"\n' : ''}`]
        fs.writeFileSync(path.join(dir, file.filename), jar([[about[0], Buffer.from(about[1])], ...(face ? [['icon.png', face]] : [])]))
        const lit = t => JSON.stringify(String(t))
        fs.writeFileSync(path.join(dir, '.index', `${m.slug}.pw.toml`),
            `filename = ${lit(file.filename)}\nname = ${lit(m.title)}\nside = "both"\nx-prismlauncher-loaders = [ ${lit(loader)} ]\nx-prismlauncher-mc-versions = [ ${lit(mc)} ]\nx-prismlauncher-release-type = ${lit(v.version_type)}\nx-prismlauncher-version-number = ${lit(v.version_number)}\nx-portal-pack-origin = ${lit(p)}\n\n[download]\nhash = ${lit(file.hashes.sha512)}\nhash-format = "sha512"\nmode = "url"\nurl = ${lit(file.url)}\n\n[update.modrinth]\nmod-id = ${lit(m.id)}\nversion = ${lit(v.id)}\n`)
        modCount++
    }
}

// Pictures from the pack's page stand in for the player's own, dated to when they last played.
const shots = []
await pooled(opened, 4, async ({ id, p, at }) => {
    const dir = path.join(gameDir(id), 'screenshots')
    const pick = projects.get(p).gallery.filter(g => /\.(png|jpe?g)$/i.test(g.raw_url || '')).slice(0, 4)
    for (const [i, g] of pick.entries()) {
        const body = await fetched(g.raw_url).catch(() => null)
        const size = body && sizeOf(body)
        // Logos and posters are not screenshots: those are wide.
        if (!size || size[0] < 800 || size[0] / size[1] < 1.5 || size[0] / size[1] > 2.4) continue
        const when = new Date((at || now) - (i * 1.7 + 0.03) * day)
        const two = n => String(n).padStart(2, '0')
        const name = `${when.getFullYear()}-${two(when.getMonth() + 1)}-${two(when.getDate())}_${two(when.getHours())}.${two(when.getMinutes())}.${two(when.getSeconds())}`
        fs.mkdirSync(dir, { recursive: true })
        const file = path.join(dir, name + path.extname(g.raw_url).toLowerCase())
        fs.writeFileSync(file, body)
        fs.utimesSync(file, when, when)
        shots.push([id, file])
    }
})

// A world's icon is a small square of the game, the way the game saves it. Drawn bands (stats-fixture.ps1) give way.
const icons = []
for (const id of dirs) {
    const saves = path.join(gameDir(id), 'saves')
    const taken = shots.filter(s => s[0] === id).map(s => s[1])
    const mine = taken.length ? taken : shots.map(s => s[1])
    if (!mine.length || !fs.existsSync(saves)) continue
    fs.readdirSync(saves).forEach((w, i) => { if (fs.existsSync(path.join(saves, w, 'level.dat'))) icons.push({ from: mine[(i + (taken.length ? 1 : parseInt(sha1(id + w).slice(0, 4), 16))) % mine.length], to: path.join(saves, w, 'icon.png') }) })
}
if (icons.length && process.platform === 'win32') {
    const list = path.join(cache, `icons-${process.pid}.json`)
    fs.writeFileSync(list, JSON.stringify(icons))
    const ps = `Add-Type -AssemblyName System.Drawing; foreach ($i in (Get-Content -Raw -Encoding UTF8 -LiteralPath '${list.replace(/'/g, "''")}' | ConvertFrom-Json)) { $s = [Drawing.Image]::FromFile($i.from); $k = [Math]::Min($s.Width, $s.Height); $b = New-Object Drawing.Bitmap 64, 64; $g = [Drawing.Graphics]::FromImage($b); $g.InterpolationMode = 'HighQualityBicubic'; $g.DrawImage($s, (New-Object Drawing.Rectangle 0, 0, 64, 64), [int](($s.Width - $k) / 2), [int](($s.Height - $k) / 2), $k, $k, 'Pixel'); $b.Save($i.to, [Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $b.Dispose(); $s.Dispose() }`
    execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', ps], { stdio: 'inherit' })
    fs.rmSync(list, { force: true })
}

// ---- the play history says what was played, so it has to agree with the instances
const history = path.join(root, 'portal-sessions.json')
if (fs.existsSync(history)) {
    const doc = JSON.parse(fs.readFileSync(history, 'utf8'))
    for (const s of doc.sessions) {
        const f = facts.get(s.id)
        if (f && s.mc) { s.mc = f.mc; s.loader = f.loader }
    }
    fs.writeFileSync(history, JSON.stringify(doc) + '\n')
}

// ---- the player: signed in, with a skin somebody would wear
const accounts = path.join(root, 'accounts.json')
if (fs.existsSync(accounts)) {
    const doc = JSON.parse(fs.readFileSync(accounts, 'utf8'))
    const a = doc.accounts?.[0]
    // Only the one make-fixture.ps1 made up.
    if (a?.profile?.id === '00000000000040008000000000000001') {
        a['msa-client-id'] = 'lab-player'
        a.profile.name = 'WrenHollow'
        a.profile.skin = { id: 'wren', url: '', variant: 'CLASSIC', data: fs.readFileSync(path.join(here, 'art', 'player.png')).toString('base64') }
        fs.writeFileSync(accounts, JSON.stringify(doc, null, 4) + '\n')
    }
}
fs.writeFileSync(marker, new Date().toISOString() + '\n')
console.log(`Real library: ${plan.length} packs, ${modCount} mods in ${opened.length} of them, ${shots.length} screenshots, ${icons.length} world icons`)
