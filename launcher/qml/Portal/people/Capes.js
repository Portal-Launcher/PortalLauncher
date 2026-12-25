.pragma library

// Mojang's capes by the name of their picture: what each is called, and what it was given for. A cape Mojang brings out
// after this version has the name the service or the account gives it, and no description.

const known = {
    "953cac8b779fe41383e675ee2b86071a71658f2180f56fbce8aa315ea70e2ed6": { name: "MINECON 2011", about: QT_TR_NOOP("For everyone who went to MINECON 2011.") },
    "a2e8d97ec79100e90a75d369d1b3ba81273c4f82bc1b737e934eed4a854be1b6": { name: "MINECON 2012", about: QT_TR_NOOP("For everyone who went to MINECON 2012.") },
    "153b1a0dfcbae953cdeb6f2c2bf6bf79943239b1372780da44bcbb29273131da": { name: "MINECON 2013", about: QT_TR_NOOP("For everyone who went to MINECON 2013.") },
    "b0cc08840700447322d953a02b965f1d65a13a603bf64b17c803c21446fe1635": { name: "MINECON 2015", about: QT_TR_NOOP("For everyone who went to MINECON 2015.") },
    "e7dfea16dc83c97df01a12fabbd1216359c0cd0ea42f9999b6e97c584963e980": { name: "MINECON 2016", about: QT_TR_NOOP("For everyone who went to MINECON 2016.") },
    "8f120319222a9f4a104e2f5cb97b2cda93199a2ee9e1585cb8d09d6f687cb761": { name: "Mojang (Classic)", about: QT_TR_NOOP("The first cape for people who work at Mojang.") },
    "5786fe99be377dfb6858859f926c4dbc995751e91cee373468c5fbf4865e7151": { name: "Mojang", about: QT_TR_NOOP("For people who worked at Mojang, before the Mojang Studios cape.") },
    "9e507afc56359978a3eb3e32367042b853cddd0995d17d0da995662913fb00f7": { name: "Mojang Studios", about: QT_TR_NOOP("For people who work at Mojang Studios.") },
    "1bf91499701404e21bd46b0191d63239a4ef76ebde88d27e4d430ac211df681e": { name: "Translator", about: QT_TR_NOOP("For people who helped translate Minecraft.") },
    "2262fb1d24912209490586ecae98aca8500df3eff91f2a07da37ee524e7e3cb6": { name: "Chinese Translator", about: QT_TR_NOOP("For people who helped translate Minecraft into Chinese.") },
    "ca29f5dd9e94fb1748203b92e36b66fda80750c87ebc18d6eafdb0e28cc1d05f": { name: "Translator (Japanese)", about: QT_TR_NOOP("For translating Minecraft into Japanese. Only one player has it.") },
    "ae677f7d98ac70a533713518416df4452fe5700365c09cf45d0d156ea9396551": { name: "Mojira Moderator", about: QT_TR_NOOP("For moderators of the Minecraft bug tracker.") },
    "ca35c56efe71ed290385f4ab5346a1826b546a54d519e6a3ff01efa01acce81": { name: "Cobalt", about: QT_TR_NOOP("For winners of a Cobalt League tournament in 2016.") },
    "3efadf6510961830f9fcc077f19b4daf286d502b5f5aafbd807c7bbffcaca245": { name: "Scrolls", about: QT_TR_NOOP("For the best players of Scrolls, another game by Mojang.") },
    "17912790ff164b93196f08ba71d0e62129304776d0f347334f8a6eae509f8a56": { name: "Realms Mapmaker", about: QT_TR_NOOP("For people whose maps are on Minecraft Realms.") },
    "70efffaf86fe5bc089608d3cb297d3e276b9eb7a8f9f2fe6659c23a2d8b18edf": { name: "Millionth Customer", about: QT_TR_NOOP("For the player who bought the one millionth copy of Minecraft.") },
    "d8f8d13a1adf9636a16c31d47f3ecc9bb8d8533108aa5ad2a01b13b1a0c55eac": { name: "Prismarine", about: QT_TR_NOOP("Given to one player.") },
    "bcfbe84c6542a4a5c213c1cacf8979b5e913dcb4ad783a8b80e3c4a7d5c8bdac": { name: "dB", about: QT_TR_NOOP("Given to one player.") },
    "23ec737f18bfe4b547c95935fc297dd767bb84ee55bfd855144d279ac9bfd9fe": { name: "Snowman", about: QT_TR_NOOP("Given to one player.") },
    "2e002d5e1758e79ba51d08d92a0f3a95119f2f435ae7704916507b6c565a7da8": { name: "Spade", about: QT_TR_NOOP("Given to one player.") },
    "2056f2eebd759cce93460907186ef44e9192954ae12b227d817eb4b55627a7fc": { name: "Birthday", about: QT_TR_NOOP("Given to one player.") },
    "5048ea61566353397247d2b7d946034de926b997d5e66c86483dfb1e031aee95": { name: "Turtle", about: QT_TR_NOOP("Given to one player.") },
    "e578ef995fabcf0a94768f9651ac3aaba30c59ef85d2438e9b3e0cc1d810652b": { name: "Valentine", about: QT_TR_NOOP("Given to one player.") },
    "fd14214cd8073059e93d9c626260f5df85e5a959181537119df56cadaf5002cc": { name: "Bacon", about: QT_TR_NOOP("Given to one player.") },
    "7706b5f5fc90329691e59277dcc66ba20572219fa8e5da472afd5235fad12cc8": { name: "Oxeye", about: QT_TR_NOOP("Named after Oxeye Game Studio. Very few people have it.") },
    "fdcf48f01ec480d1d7cbec27f7ddce48c9da2be6724641109444dae58d4cd013": { name: "Blueprint", about: QT_TR_NOOP("A test cape. Very few people have it.") },
    "2340c0e03dd24a11b15a8b33c2a7e9e32abb2051b2481d0ba7defd635ca7a933": { name: "Migrator", about: QT_TR_NOOP("For moving a Mojang account to a Microsoft account.") },
    "f9a76537647989f9a0b6d001e320dac591c359e9e61a31f4ce11c88f207f0ad4": { name: "Vanilla", about: QT_TR_NOOP("For owning both Java and Bedrock Edition before June 2022.") },
    "afd553b39358a24edfe3b8a9a939fa5fa4faa4d9a9c3d6af8eafb377fa05c2bb": { name: "Cherry Blossom", about: QT_TR_NOOP("For voting in the 2023 Mob Vote.") },
    "cd9d82ab17fd92022dbd4a86cde4c382a7540e117fae7b9a2853658505a80625": { name: "15th Anniversary", about: QT_TR_NOOP("Free in 2024, for Minecraft's 15th anniversary.") },
    "cb40a92e32b57fd732a00fc325e7afb00a7ca74936ad50d8e860152e482cfbde": { name: "Purple Heart", about: QT_TR_NOOP("For watching Minecraft on Twitch in 2024.") },
    "569b7f2a1d00d26f30efe3f9ab9ac817b1e6d35f4f3cfb0324ef2d328223d350": { name: "Follower's", about: QT_TR_NOOP("For watching Minecraft on TikTok in 2024.") },
    "56c35628fe1c4d59dd52561a3d03bfa4e1a76d397c8b9c476c2f77cb6aebb1df": { name: "MCC 15th Year", about: QT_TR_NOOP("For finishing the challenges at the MCC 15th anniversary party in 2024.") },
    "7658c5025c77cfac7574aab3af94a46a8886e3b7722a895255fbf22ab8652434": { name: "Minecraft Experience", about: QT_TR_NOOP("For visiting Minecraft Experience: Villager Rescue.") },
    "5c29410057e32abec02d870ecb52ec25fb45ea81e785a7854ae8429d7236ca26": { name: "Mojang Office", about: QT_TR_NOOP("For a challenge in the Eerie Mojang Office Party event.") },
    "1de21419009db483900da6298a1e6cbf9f1bc1523a0dcdc16263fab150693edd": { name: "Home", about: QT_TR_NOOP("For watching Minecraft on Twitch in 2025, for A Minecraft Movie.") },
    "4b5de481e1b41f51c678155ff965c7e9526c7c641aaaf97a501916c7cb101c4b": { name: "Home", about: QT_TR_NOOP("For watching Minecraft on Twitch in 2025, for A Minecraft Movie.") },
    "dbc21e222528e30dc88445314f7be6ff12d3aeebc3c192054fba7e3b3f8c77b1": { name: "Menace", about: QT_TR_NOOP("For watching Minecraft on TikTok in 2025, for A Minecraft Movie.") },
    "b1fc59bc3de3cda3ed4d99c3d65b721c57cec900ece350cbda6f451099e078e7": { name: "Menace", about: QT_TR_NOOP("For watching Minecraft on TikTok in 2025, for A Minecraft Movie.") },
    "308b32a9e303155a0b4262f9e5483ad4a22e3412e84fe8385a0bdd73dc41fa89": { name: "Yearn", about: QT_TR_NOOP("For finishing the challenges in the A Minecraft Movie event in 2025.") },
    "5ec930cdd2629c8771655c60eebeb867b4b6559b0e6d3bc71c40c96347fa03f0": { name: "Common", about: QT_TR_NOOP("For playing Bedrock Edition with a Microsoft account.") },
    "28de4a81688ad18b49e735a273e086c18f1e3966956123ccb574034c06f5d336": { name: "Pan", about: QT_TR_NOOP("Free for every player.") },
    "99aba02ef05ec6aa4d42db8ee43796d6cd50e4b2954ab29f0caeb85f96bf52a1": { name: "Founder's", about: QT_TR_NOOP("Free from the Minecraft Marketplace.") },
    "5e6f3193e74cd16cdd6637d9bae5484e3a37ff2a14c2d157c659a07810b1bdca": { name: "Copper", about: QT_TR_NOOP("From the Copper Age promotions in 2025.") },
    "a3f6e4f14801f3ea55e3d95b9b4ef3b5e8802d947f669de93d6ec4b9354a436b": { name: "Zombie Horse", about: QT_TR_NOOP("For the Spear Mayhem challenge in 2025.") },
    "fe8a02dfe9e390e44ff33d69feef9d3943f76d3901015bbd50f0b67722d288bd": { name: "Moonlight Trail", about: QT_TR_NOOP("For visiting Minecraft Experience: Moonlight Trail.") },
    "479eacefa3cdd7aca94207f36c0dd449653ddf259daf40544a5866baf05eee22": { name: "Crafter", about: QT_TR_NOOP("For a quest at TwitchCon Rotterdam in 2026.") },
    "2c579968c64c1719740fd8c2a451461879b238002574fce48f7d1a7c36a1c7d4": { name: "Builder", about: QT_TR_NOOP("For watching Minecraft on Twitch or TikTok in 2026.") },
    "24aafc451aa2cc34ddc7265211678585c0ef4da4d32edb75ecec1bd8b5408381": { name: "Twisted", about: QT_TR_NOOP("For pre-ordering Minecraft Dungeons II.") },
    "bb384a1079b9a6f2811520c7991b6e8150d02e5a96457e44509e30822f72f38e": { name: "Hero", about: QT_TR_NOOP("For playing both Minecraft Dungeons games.") },
    "7c418dfbd37412a55e9f1425c9807a591ad10cf71b1edb576a587be9114c277f": { name: "Aurora", about: QT_TR_NOOP("For watching the launch of Minecraft Dungeons II in 2026.") },
    "8ceca07cadf7ab8ece2cb9506f440ea3c69c28f6e0aec1c01b7c0e995ab40295": { name: "Snow Golem", about: QT_TR_NOOP("For a code in Minecraft Dungeons II in December 2026.") },
    "68132f1cd400305b4f8e96657cafb8b3449aefd22cb543061a9854c80a9b51e0": { name: "Pounce", about: QT_TR_NOOP("From the Snowball Showdown event in December 2026.") },
    "55032453be4d78f15d16b12c39147fbf904a25c026e977173eb16d095d81eb9b": { name: "Cold Shoulder", about: QT_TR_NOOP("From the Snowball Showdown event in December 2026.") },
    "1c4803aeca9de2a7a493a400313d084db932e2a5f512461cbc2e5586850b55a0": { name: "Winter Wings", about: QT_TR_NOOP("From the Snowball Showdown event in December 2026.") }
}

function name(hash, said) {
    return known[hash] ? known[hash].name : said || qsTr("Unknown cape")
}
function about(hash) {
    return known[hash] ? qsTr(known[hash].about) : ""
}
