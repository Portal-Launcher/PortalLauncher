// SPDX-License-Identifier: GPL-3.0-only
// Makes a made-up Minecraft world with real region files: hills, rivers, a sea, woods, desert and snow, a village with
// roads and a storage hall, a Nether, an End and a mod's dimension. For pictures and checks of what reads worlds.
//
//   node tools/dev/world-fixture.mjs <fixture> <instance folder> [world name] [--size 3] [--seed 7] [--damage]
//
// <fixture> has to be a folder make-fixture.ps1 or stats-fixture.ps1 made; nothing else is written to.
// --size: how many regions the overworld reaches from the middle. --damage: a few chunks that cannot be read.
import { deflateSync, gzipSync } from 'node:zlib'
import { existsSync, mkdirSync, writeFileSync, rmSync } from 'node:fs'
import { join } from 'node:path'

const argv = process.argv.slice(2)
const option = (name, or) => { const i = argv.indexOf('--' + name); if (i < 0) return or; const v = argv.splice(i, 2)[1]; return Number(v) }
const flag = name => { const i = argv.indexOf('--' + name); if (i < 0) return false; argv.splice(i, 1); return true }
const SIZE = option('size', 3), SEED = option('seed', 7), DAMAGE = flag('damage')
const [fixture, instance, worldName = 'Riverbend'] = argv
if (!fixture || !instance) { console.error('world-fixture.mjs <fixture> <instance folder> [world name]'); process.exit(2) }
if (!existsSync(join(fixture, '.portal-fixture'))) { console.error(`${fixture} is not a fixture. Refusing to write to it.`); process.exit(2) }
const base = join(fixture, 'instances', instance)
if (!existsSync(base)) { console.error(`${base} is not there.`); process.exit(2) }
const game = ['minecraft', '.minecraft'].map(d => join(base, d)).find(existsSync) ?? join(base, '.minecraft')
const world = join(game, 'saves', worldName)
rmSync(world, { recursive: true, force: true })
mkdirSync(world, { recursive: true })

// ---- NBT, big-endian
const T = { Byte: 1, Int: 3, Long: 4, Double: 6, ByteArray: 7, String: 8, List: 9, Compound: 10, IntArray: 11, LongArray: 12 }
let buf = Buffer.allocUnsafe(8 << 20), at = 0
const u8 = v => { buf[at++] = v }, i16 = v => { at = buf.writeUInt16BE(v & 0xffff, at) }, i32 = v => { at = buf.writeInt32BE(v | 0, at) }
const text = s => { const n = buf.write(s, at + 2, 'utf8'); buf.writeUInt16BE(n, at); at += 2 + n }
const tag = (t, name) => { u8(t); text(name) }
const int = (n, v) => { tag(T.Int, n); i32(v) }, byte = (n, v) => { tag(T.Byte, n); u8(v) }, str = (n, v) => { tag(T.String, n); text(v) }
const long = (n, v) => { tag(T.Long, n); at = buf.writeBigInt64BE(BigInt(v), at) }
const list = (n, t, many) => { tag(T.List, n); u8(t); i32(many) }
const open = n => tag(T.Compound, n), close = () => u8(0)
const root = fill => { at = 0; u8(T.Compound); text(''); fill(); close(); return Buffer.from(buf.subarray(0, at)) }

// ---- noise
const hash = (x, z, s) => { let h = Math.imul(x, 374761393) ^ Math.imul(z, 668265263) ^ Math.imul(s + SEED, 2147483647 ^ 0x5bd1e995); h = Math.imul(h ^ (h >>> 13), 1274126177); return ((h ^ (h >>> 16)) >>> 0) / 4294967296 }
const smooth = t => t * t * (3 - 2 * t)
const value = (x, z, s) => { const x0 = Math.floor(x), z0 = Math.floor(z), u = smooth(x - x0), v = smooth(z - z0); const a = hash(x0, z0, s), b = hash(x0 + 1, z0, s), c = hash(x0, z0 + 1, s), d = hash(x0 + 1, z0 + 1, s); return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v }
const noise = (x, z, s, octaves) => { let sum = 0, amp = 0.5, all = 0; for (let o = 0; o < octaves; o++) { sum += value(x, z, s + o * 31) * amp; all += amp; amp /= 2; x *= 2.03; z *= 2.03 } return sum / all }

// ---- the land
const SEA = 62
function column(x, z) {
    const wide = noise(x / 900, z / 900, 1, 3), rough = noise(x / 170, z / 170, 5, 4), warm = noise(x / 1300 + 9, z / 1300, 11, 2), wet = noise(x / 420, z / 420 + 5, 17, 3)
    let h = 34 + wide * 60 + (rough - 0.5) * 26
    const peaks = Math.max(0, wide - 0.56) * 5
    h += peaks * Math.pow(1 - Math.abs(noise(x / 260, z / 260, 23, 4) * 2 - 1), 2) * 110
    const river = Math.abs(noise(x / 620 + 3, z / 620, 41, 3) - 0.5)
    if (river < 0.02 && h > SEA - 6) h = Math.min(h, SEA - 5 + river * 420)
    else if (river < 0.06 && h > SEA) h = SEA + (h - SEA) * smooth(Math.min(1, (river - 0.02) / 0.04)) + 1
    // Somebody flattened the middle and built there.
    const away = Math.hypot(x, z)
    if (away < 190) { const flat = smooth(Math.min(1, Math.max(0, (190 - away) / 90))); h = h * (1 - flat) + 68 * flat }
    h = Math.max(8, Math.min(230, Math.round(h)))
    let biome = 'minecraft:plains'
    if (h < SEA - 1) biome = river < 0.03 ? 'minecraft:river' : 'minecraft:ocean'
    else if (h <= SEA + 1) biome = 'minecraft:beach'
    else if (warm > 0.6) biome = wet > 0.52 ? 'minecraft:savanna' : 'minecraft:desert'
    else if (warm < 0.36) biome = wet > 0.5 ? 'minecraft:snowy_taiga' : 'minecraft:snowy_plains'
    else if (wet > 0.6) biome = 'minecraft:dark_forest'
    else if (wet > 0.47) biome = 'minecraft:forest'
    else if (wet < 0.33) biome = 'minecraft:birch_forest'
    return { h, biome, wet, warm }
}
const roof = ['minecraft:red_terracotta', 'minecraft:dark_oak_planks', 'minecraft:spruce_planks', 'minecraft:bricks', 'minecraft:deepslate_tiles']
const houses = []
for (let i = 0; i < 46; i++) { const a = i * 2.4, r = 26 + i * 3.1; houses.push({ x: Math.round(Math.cos(a) * r), z: Math.round(Math.sin(a) * r), w: 4 + Math.floor(hash(i, 1, 77) * 5), d: 4 + Math.floor(hash(i, 2, 77) * 5), top: roof[Math.floor(hash(i, 3, 77) * roof.length)] }) }
const farms = [[60, -70, 26, 18, 'minecraft:wheat'], [92, -66, 20, 22, 'minecraft:carrots'], [-110, 48, 30, 20, 'minecraft:wheat'], [-104, 74, 24, 18, 'minecraft:pumpkin']]
// What stands on a column: [{ from, to, block }], the highest last.
function built(x, z, h) {
    if (Math.hypot(x, z) > 900) return null
    const out = []
    for (const s of houses) if (Math.abs(x - s.x) <= s.w && Math.abs(z - s.z) <= s.d) { const rise = Math.min(s.w - Math.abs(x - s.x), 4); out.push([h + 1, h + 4, 'minecraft:oak_planks'], [h + 5, h + 5 + rise, s.top]); return out }
    for (const [fx, fz, w, d, crop] of farms) if (x >= fx && x < fx + w && z >= fz && z < fz + d) return (x - fx) % 9 === 4 ? [[h, h, 'minecraft:water']] : [[h, h, 'minecraft:farmland'], [h + 1, h + 1, crop]]
    // The storage hall
    if (x >= 24 && x < 56 && z >= 26 && z < 58) return [[h + 1, h + 7, 'minecraft:stone_bricks'], [h + 8, h + 8, (x + z) % 7 === 0 ? 'minecraft:sea_lantern' : 'minecraft:smooth_quartz']]
    // Roads, one of them a long railway to the east
    const wind = Math.round(Math.sin(x / 38) * 7)
    if (Math.abs(z - wind) <= 2 && Math.abs(x) < 880) return [[Math.max(h, SEA + 1), Math.max(h, SEA + 1), h < SEA ? 'minecraft:spruce_planks' : 'minecraft:gravel']]
    if (Math.abs(x + Math.round(Math.sin(z / 30) * 5)) <= 2 && Math.abs(z) < 330) return [[Math.max(h, SEA + 1), Math.max(h, SEA + 1), h < SEA ? 'minecraft:spruce_planks' : 'minecraft:cobblestone']]
    return null
}
function tree(x, z, biome) {
    const often = { 'minecraft:forest': 0.62, 'minecraft:dark_forest': 0.92, 'minecraft:birch_forest': 0.5, 'minecraft:snowy_taiga': 0.6, 'minecraft:plains': 0.05, 'minecraft:savanna': 0.12 }[biome] ?? 0
    if (!often) return 0
    const gx = Math.floor(x / 6), gz = Math.floor(z / 6)
    if (hash(gx, gz, 91) > often) return 0
    const cx = gx * 6 + 2 + hash(gx, gz, 92) * 2, cz = gz * 6 + 2 + hash(gx, gz, 93) * 2, d = Math.hypot(x - cx, z - cz)
    return d < 3.1 ? Math.round(8 - d * 1.6) : 0
}
const leafOf = { 'minecraft:birch_forest': 'minecraft:birch_leaves', 'minecraft:snowy_taiga': 'minecraft:spruce_leaves', 'minecraft:dark_forest': 'minecraft:dark_oak_leaves', 'minecraft:savanna': 'minecraft:acacia_leaves' }

// ---- a chunk, from what each column is made of
function sections(columns, fromY, toY, blockAt, biomeAt) {
    const many = (toY - fromY) >> 4
    list('sections', T.Compound, many)
    const cells = new Uint16Array(4096)
    for (let s = 0; s < many; s++) {
        const y0 = fromY + s * 16, names = [], index = new Map()
        let i = 0
        for (let y = 0; y < 16; y++) for (let z = 0; z < 16; z++) for (let x = 0; x < 16; x++) {
            const name = blockAt(columns[z * 16 + x], x, y0 + y, z)
            let n = index.get(name)
            if (n === undefined) { n = names.length; names.push(name); index.set(name, n) }
            cells[i++] = n
        }
        byte('Y', (y0 >> 4) & 255)
        open('block_states')
        list('palette', T.Compound, names.length)
        for (const n of names) { str('Name', n); close() }
        if (names.length > 1) {
            const bits = Math.max(4, 32 - Math.clz32(names.length - 1)), each = Math.floor(64 / bits), longs = Math.ceil(4096 / each)
            tag(T.LongArray, 'data'); i32(longs)
            for (let l = 0; l < longs; l++) {
                let lo = 0, hi = 0
                for (let k = 0; k < each; k++) { const v = cells[l * each + k] ?? 0, b = k * bits; if (b < 32) { lo |= v << b; if (b + bits > 32) hi |= v >>> (32 - b) } else hi |= v << (b - 32) }
                i32(hi); i32(lo)
            }
        }
        close()
        open('biomes'); list('palette', T.String, 1); text(biomeAt); close()
        close()
    }
}
function chunk(cx, cz, { fromY, toY, blockAt, biome, lived, chests = 0, status = 'minecraft:full', columnsOf }) {
    const columns = new Array(256)
    for (let z = 0; z < 16; z++) for (let x = 0; x < 16; x++) columns[z * 16 + x] = columnsOf(cx * 16 + x, cz * 16 + z)
    return root(() => {
        int('DataVersion', 3955); int('xPos', cx); int('zPos', cz); int('yPos', fromY >> 4)
        str('Status', status); long('InhabitedTime', Math.round(lived * 20)); long('LastUpdate', 900000)
        sections(columns, fromY, toY, blockAt, biome ?? columns[136].biome)
        list('block_entities', T.Compound, chests)
        for (let i = 0; i < chests; i++) {
            str('id', i % 9 === 0 ? 'minecraft:barrel' : 'minecraft:chest'); int('x', cx * 16 + (i & 15)); int('y', 70 + (i >> 8)); int('z', cz * 16 + ((i >> 4) & 15))
            list('Items', T.Compound, 27)
            for (let k = 0; k < 27; k++) { byte('Slot', k); int('count', 1 + Math.floor(Math.random() * 64)); str('id', 'minecraft:' + ['oak_log', 'iron_ingot', 'cobblestone', 'redstone', 'bread', 'gold_nugget', 'arrow'][Math.floor(Math.random() * 7)]); str('tag', Math.random().toString(36).slice(2)); close() }
            close()
        }
    })
}
function region(folder, rx, rz, make) {
    const parts = [], head = Buffer.alloc(8192)
    let sector = 2, many = 0
    for (let z = 0; z < 32; z++) for (let x = 0; x < 32; x++) {
        const nbt = make(rx * 32 + x, rz * 32 + z)
        if (!nbt) continue
        const packedNbt = deflateSync(nbt, { level: 4 }), length = packedNbt.length + 5, sectors = Math.ceil(length / 4096)
        const block = Buffer.alloc(sectors * 4096)
        block.writeUInt32BE(packedNbt.length + 1, 0); block[4] = 2; packedNbt.copy(block, 5)
        if (DAMAGE && rx === 0 && rz === 0 && x === 20 && z >= 20 && z < 23) block.fill(0x5a, 60, 400)
        head.writeUInt32BE((sector << 8) | sectors, (z * 32 + x) * 4); head.writeUInt32BE(1760000000, 4096 + (z * 32 + x) * 4)
        parts.push(block); sector += sectors; many++
    }
    if (!many) return 0
    mkdirSync(folder, { recursive: true })
    writeFileSync(join(folder, `r.${rx}.${rz}.mca`), Buffer.concat([head, ...parts]))
    return many
}

const ore = (x, y, z) => { const h = hash(x * 31 + y, z * 17 - y, 7); return h < 0.006 ? 'minecraft:coal_ore' : h < 0.009 ? 'minecraft:iron_ore' : h < 0.05 ? 'minecraft:andesite' : 'minecraft:stone' }
const overColumn = (x, z) => { const c = column(x, z); c.built = built(x, z, c.h); c.tree = c.built || c.h <= SEA + 1 ? 0 : tree(x, z, c.biome); c.x = x; c.z = z; return c }
function overBlock(c, _x, y) {
    if (c.built) for (let i = c.built.length - 1; i >= 0; i--) if (y >= c.built[i][0] && y <= c.built[i][1]) return c.built[i][2]
    if (y > c.h) {
        if (y <= SEA) return y === SEA && c.warm < 0.33 ? 'minecraft:ice' : 'minecraft:water'
        if (c.tree && y <= c.h + c.tree && y > c.h + 2) return leafOf[c.biome] ?? 'minecraft:oak_leaves'
        if (y === c.h + 1 && (c.biome.includes('snowy') || c.h > 128)) return 'minecraft:snow'
        return 'minecraft:air'
    }
    if (y < c.h - 3) return ore(c.x, y, c.z)
    if (c.h > 108) return 'minecraft:stone'
    if (c.biome === 'minecraft:desert' || c.biome === 'minecraft:beach') return 'minecraft:sand'
    if (c.h < SEA) return hash(c.x >> 3, c.z >> 3, 3) < 0.3 ? 'minecraft:gravel' : 'minecraft:sand'
    return y === c.h ? 'minecraft:grass_block' : 'minecraft:dirt'
}
// How long somebody was near, in seconds: long at home, some along the railway, less far out.
function lived(cx, cz) {
    const x = cx * 16, z = cz * 16, d = Math.hypot(x, z)
    let s = 260000 * Math.exp(-d / 95)
    if (Math.abs(z) < 110 && x > 0 && x < 900) s += 5200 * Math.exp(-Math.abs(z) / 40)
    s += 26000 * Math.exp(-Math.hypot(x - 870, z - 30) / 60)
    return s < 25 ? 0 : s * (0.7 + 0.6 * hash(cx, cz, 5))
}
// The seen part of a world has the ragged edge of somebody's walks, not a square one.
const seen = (cx, cz) => { const a = Math.atan2(cz, cx), r = SIZE * 32 * (0.55 + 0.42 * noise(Math.cos(a) * 2 + 4, Math.sin(a) * 2 + 4, 63, 3)); return Math.hypot(cx, cz) < r || (cx > 0 && cx < SIZE * 30 && Math.abs(cz) < 11) }

let chunks = 0
for (let rz = -SIZE; rz < SIZE; rz++) for (let rx = -SIZE; rx < SIZE; rx++)
    chunks += region(join(world, 'region'), rx, rz, (cx, cz) => !seen(cx, cz) ? null : chunk(cx, cz, { fromY: 32, toY: 160, blockAt: overBlock, columnsOf: overColumn, lived: lived(cx, cz), chests: cx >= 1 && cx <= 3 && cz >= 1 && cz <= 3 ? 120 + 60 * cx : 0 }))
const over = chunks

const netherColumn = (x, z) => ({ h: Math.round(20 + noise(x / 60, z / 60, 201, 4) * 60), biome: noise(x / 240, z / 240, 210, 2) > 0.52 ? 'minecraft:crimson_forest' : noise(x / 200, z / 200, 214, 2) > 0.55 ? 'minecraft:soul_sand_valley' : 'minecraft:nether_wastes' })
const netherBlock = (c, x, y, z) => y >= 124 ? 'minecraft:bedrock' : y > 104 ? 'minecraft:netherrack' : y > c.h ? (y <= 31 + 8 ? 'minecraft:lava' : 'minecraft:air') : y === c.h ? (c.biome === 'minecraft:crimson_forest' ? 'minecraft:crimson_nylium' : c.biome === 'minecraft:soul_sand_valley' ? 'minecraft:soul_sand' : 'minecraft:netherrack') : hash(x + y * 7, z, 9) < 0.02 ? 'minecraft:nether_quartz_ore' : 'minecraft:netherrack'
for (const [rx, rz] of [[0, 0], [-1, 0], [0, -1], [-1, -1]])
    chunks += region(join(world, 'DIM-1', 'region'), rx, rz, (cx, cz) => Math.hypot(cx - 3, cz + 2) > 21 + 6 * hash(cx >> 2, cz >> 2, 4) ? null : chunk(cx, cz, { fromY: 0, toY: 128, blockAt: netherBlock, columnsOf: netherColumn, lived: Math.hypot(cx, cz) < 6 ? 5400 : 60 }))
const endColumn = (x, z) => { const d = Math.hypot(x, z); return { h: d < 92 + noise(x / 30, z / 30, 301, 3) * 34 ? Math.round(58 + noise(x / 40, z / 40, 303, 3) * 8) : -1, biome: 'minecraft:the_end', pillar: [...Array(10)].some((_, i) => Math.hypot(x - 43 * Math.cos(i * 0.628), z - 43 * Math.sin(i * 0.628)) < 3.4) } }
const endBlock = (c, x, y) => c.pillar && y < 88 && y > 40 ? 'minecraft:obsidian' : c.h > 0 && y <= c.h && y > 40 ? 'minecraft:end_stone' : 'minecraft:air'
for (const [rx, rz] of [[0, 0], [-1, 0], [0, -1], [-1, -1]])
    chunks += region(join(world, 'DIM1', 'region'), rx, rz, (cx, cz) => Math.hypot(cx, cz) > 13 ? null : chunk(cx, cz, { fromY: 0, toY: 128, blockAt: endBlock, columnsOf: endColumn, lived: 1500 }))
// A mod's dimension, with blocks Portal has never heard of
const skyColumn = (x, z) => { const n = noise(x / 70, z / 70, 401, 4); return { h: n > 0.5 ? Math.round(70 + (n - 0.5) * 120) : -1, biome: 'aether:skyroot_meadow', t: tree(x, z, 'minecraft:forest') } }
const skyBlock = (c, x, y) => c.h < 0 ? 'minecraft:air' : y > c.h ? (c.t && y <= c.h + c.t && y > c.h + 2 ? 'aether:golden_oak_leaves' : 'minecraft:air') : y === c.h ? 'aether:aether_grass_block' : y > c.h - 14 ? 'aether:holystone' : 'minecraft:air'
for (const [rx, rz] of [[0, 0], [-1, 0]])
    chunks += region(join(world, 'dimensions', 'aether', 'the_aether', 'region'), rx, rz, (cx, cz) => Math.hypot(cx, cz - 14) > 19 ? null : chunk(cx, cz, { fromY: 32, toY: 144, blockAt: skyBlock, columnsOf: skyColumn, lived: 240 }))

// ---- the rest of a world
writeFileSync(join(world, 'level.dat'), gzipSync(root(() => {
    open('Data')
    str('LevelName', worldName); int('DataVersion', 3955); int('GameType', 0); int('SpawnX', 8); int('SpawnY', 70); int('SpawnZ', -6); long('LastPlayed', Date.now() - 86400000 * 2); byte('hardcore', 0); byte('Difficulty', 2)
    open('Version'); int('Id', 3955); str('Name', '1.21.1'); str('Series', 'main'); byte('Snapshot', 0); close()
    close()
})))
const filler = (path, bytes) => { mkdirSync(join(world, path, '..'), { recursive: true }); const b = Buffer.alloc(bytes); for (let i = 0; i < bytes; i += 4) b.writeUInt32LE(Math.imul(i + 1, 2654435761) >>> 0, i); writeFileSync(join(world, path), b) }
filler('data/DistantHorizons.sqlite', 38_000_000)
filler('data/map_0.dat', 24_000); filler('data/map_1.dat', 22_000); filler('data/create_tracks.dat', 1_900_000)
filler('playerdata/11111111-2222-4333-8444-555555555555.dat', 46_000); filler('stats/11111111-2222-4333-8444-555555555555.json', 9_000)
filler('datapacks/towns.zip', 3_400_000)
console.log(`${world}: ${over} chunks in the overworld, ${chunks} in all`)
