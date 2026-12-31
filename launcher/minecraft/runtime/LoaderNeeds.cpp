// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/runtime/LoaderNeeds.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>

#include <toml++/toml.h>
#include <zlib.h>

#include <algorithm>
#include <string>

#include "minecraft/runtime/McVersion.h"

namespace Runtime {

namespace {

const QString FabricFile = QStringLiteral("fabric.mod.json");
const QString QuiltFile = QStringLiteral("quilt.mod.json");
const QString ForgeFile = QStringLiteral("META-INF/mods.toml");
const QString NeoForgeFile = QStringLiteral("META-INF/neoforge.mods.toml");

const QString FabricLoaderId = QStringLiteral("fabricloader");
const QString QuiltLoaderId = QStringLiteral("quilt_loader");
const QString ForgeId = QStringLiteral("forge");
const QString NeoForgeId = QStringLiteral("neoforge");
const QString MinecraftId = QStringLiteral("minecraft");

// ---- versions

struct Version {
    QList<qint64> numbers;
    /** what follows the first '-', cut at the dots; "1.21-" has nothing there, and still sorts below 1.21 */
    QStringList pre;
    bool hasPre = false;

    bool valid() const { return !numbers.isEmpty(); }
    qint64 at(qsizetype i) const { return i < numbers.size() ? numbers.at(i) : 0; }
};

Version parseVersion(QString text)
{
    Version version;
    text = text.trimmed();
    if (const qsizetype plus = text.indexOf(QLatin1Char('+')); plus >= 0)
        text.truncate(plus);
    if (const qsizetype dash = text.indexOf(QLatin1Char('-')); dash >= 0) {
        version.hasPre = true;
        version.pre = text.mid(dash + 1).split(QLatin1Char('.'), Qt::SkipEmptyParts);
        text.truncate(dash);
    }
    const QStringList parts = text.split(QLatin1Char('.'));
    QList<qint64> numbers;
    for (const QString& part : parts) {
        bool isNumber = false;
        const qint64 number = part.toLongLong(&isNumber);
        if (!isNumber || number < 0)
            return {};
        numbers.append(number);
    }
    version.numbers = numbers;
    return version;
}

int compareText(const QString& a, const QString& b)
{
    bool aNumber = false;
    bool bNumber = false;
    const qint64 x = a.toLongLong(&aNumber);
    const qint64 y = b.toLongLong(&bNumber);
    if (aNumber && bNumber)
        return x < y ? -1 : (x > y ? 1 : 0);
    if (aNumber != bNumber)
        return aNumber ? -1 : 1;  // numbers sort below words
    return QString::compare(a, b);
}

int compareVersions(const Version& a, const Version& b)
{
    for (qsizetype i = 0; i < std::max(a.numbers.size(), b.numbers.size()); ++i) {
        if (a.at(i) != b.at(i))
            return a.at(i) < b.at(i) ? -1 : 1;
    }
    if (a.hasPre != b.hasPre)
        return a.hasPre ? -1 : 1;
    for (qsizetype i = 0; i < std::max(a.pre.size(), b.pre.size()); ++i) {
        if (i >= a.pre.size())
            return -1;
        if (i >= b.pre.size())
            return 1;
        if (const int order = compareText(a.pre.at(i), b.pre.at(i)); order != 0)
            return order;
    }
    return 0;
}

bool fabricTermAllows(const QString& term, const Version& have)
{
    static const QRegularExpression shape(QStringLiteral("^(>=|<=|>|<|=|~|\\^)?(.*)$"));
    const QRegularExpressionMatch match = shape.match(term);
    const QString op = match.captured(1);
    const QString text = match.captured(2);
    if (text == QLatin1String("*"))
        return true;

    // "1.20.x": the numbers before the wildcard have to be the same
    static const QRegularExpression wildcard(QStringLiteral("^([0-9.]+)\\.[xX*]$"));
    if (const QRegularExpressionMatch wild = wildcard.match(text); wild.hasMatch()) {
        const Version prefix = parseVersion(wild.captured(1));
        if (!prefix.valid() || !(op.isEmpty() || op == QLatin1String("=")))
            return true;
        for (qsizetype i = 0; i < prefix.numbers.size(); ++i) {
            if (have.at(i) != prefix.at(i))
                return false;
        }
        return true;
    }

    const Version want = parseVersion(text);
    if (!want.valid())
        return true;
    const int order = compareVersions(have, want);
    if (op == QLatin1String(">="))
        return order >= 0;
    if (op == QLatin1String("<="))
        return order <= 0;
    if (op == QLatin1String(">"))
        return order > 0;
    if (op == QLatin1String("<"))
        return order < 0;
    if (op == QLatin1String("~"))
        return order >= 0 && have.at(0) == want.at(0) && have.at(1) == want.at(1);
    if (op == QLatin1String("^"))
        return order >= 0 && have.at(0) == want.at(0);
    return order == 0;
}

// ---- metadata files

QList<LoaderNeeds::Need> fabricNeeds(const QByteArray& contents)
{
    QList<LoaderNeeds::Need> out;
    const QJsonObject depends = lenientObject(contents).value(QLatin1String("depends")).toObject();
    for (const QString& id : { FabricLoaderId, MinecraftId }) {
        const QStringList ranges = rangesOf(depends.value(id));
        if (!ranges.isEmpty())
            out.append(LoaderNeeds::Need{ id, ranges });
    }
    return out;
}

QList<LoaderNeeds::Need> quiltNeeds(const QByteArray& contents)
{
    QList<LoaderNeeds::Need> out;
    const QJsonObject mod = lenientObject(contents).value(QLatin1String("quilt_loader")).toObject();
    const QJsonArray depends = mod.value(QLatin1String("depends")).toArray();
    for (const QJsonValue& value : depends) {
        const QJsonObject dependency = value.toObject();
        const QString id = dependency.value(QLatin1String("id")).toString();
        const bool known = id == QuiltLoaderId || id == FabricLoaderId || id == MinecraftId;
        if (!known || dependency.value(QLatin1String("optional")).toBool())
            continue;
        const QStringList ranges = rangesOf(dependency.value(QLatin1String("versions")));
        if (!ranges.isEmpty())
            out.append(LoaderNeeds::Need{ id, ranges });
    }
    return out;
}

void readTomlDependencies(const toml::array& list, QList<LoaderNeeds::Need>& out)
{
    for (const auto& item : list) {
        const toml::table* dependency = item.as_table();
        if (!dependency)
            continue;
        const auto text = [dependency](const char* key) {
            const auto* value = (*dependency)[key].as_string();
            return value ? QString::fromStdString(value->get()) : QString();
        };
        const QString id = text("modId").toLower();
        if (id != ForgeId && id != NeoForgeId && id != MinecraftId)
            continue;
        // NeoForge has "type", Forge has "mandatory"; with neither it is required
        const QString type = text("type").toLower();
        const auto* mandatory = (*dependency)["mandatory"].as_boolean();
        if ((!type.isEmpty() && type != QLatin1String("required")) || (mandatory && !mandatory->get()))
            continue;
        if (text("side").toUpper() == QLatin1String("SERVER"))
            continue;
        const QString range = text("versionRange");
        if (!range.isEmpty())
            out.append(LoaderNeeds::Need{ id, QStringList{ range } });
    }
}

QList<LoaderNeeds::Need> tomlNeeds(const QByteArray& contents)
{
    toml::table root;
#if TOML_EXCEPTIONS
    // std::exception and not toml::parse_error, see ReadMCModTOML
    try {
        root = toml::parse(contents.toStdString());
    } catch ([[maybe_unused]] const std::exception& error) {
        return {};
    }
#else
    toml::parse_result result = toml::parse(contents.toStdString());
    if (!result)
        return {};
    root = result.table();
#endif
    QList<LoaderNeeds::Need> out;
    // normally [[dependencies.<mod id>]], in some old files [[dependencies]]
    if (const toml::array* list = root["dependencies"].as_array()) {
        readTomlDependencies(*list, out);
    } else if (const toml::table* byMod = root["dependencies"].as_table()) {
        // The loaders look a mod's own table up and no other: a leftover of the example mod says nothing.
        QStringList ids;
        if (const toml::array* mods = root["mods"].as_array()) {
            for (const auto& item : *mods) {
                const toml::table* mod = item.as_table();
                if (const auto* id = mod ? (*mod)["modId"].as_string() : nullptr)
                    ids.append(QString::fromStdString(id->get()));
            }
        }
        for (auto it = byMod->cbegin(); it != byMod->cend(); ++it) {
            if (!ids.isEmpty() && !ids.contains(QString::fromStdString(std::string(it->first.str()))))
                continue;
            if (const toml::array* ofMod = it->second.as_array())
                readTomlDependencies(*ofMod, out);
        }
    }
    return out;
}

// ---- zip

constexpr qint64 MaxTail = 22 + 0xffff;        // the end record and the longest comment it can have
constexpr qint64 MaxIndex = 16 * 1024 * 1024;  // far above any mod's

quint16 le16(const QByteArray& bytes, qint64 at)
{
    return qFromLittleEndian<quint16>(bytes.constData() + at);
}

quint32 le32(const QByteArray& bytes, qint64 at)
{
    return qFromLittleEndian<quint32>(bytes.constData() + at);
}

std::optional<QByteArray> inflated(const QByteArray& packed, qint64 size)
{
    QByteArray out(size, Qt::Uninitialized);
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return std::nullopt;
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(packed.constData()));
    stream.avail_in = static_cast<uInt>(packed.size());
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const int status = inflate(&stream, Z_FINISH);
    const bool complete = status == Z_STREAM_END && stream.total_out == static_cast<uLong>(size);
    inflateEnd(&stream);
    if (!complete)
        return std::nullopt;
    return out;
}

}  // namespace

QString leastOf(const QStringList& ranges)
{
    if (ranges.size() != 1)
        return {};
    static const QRegularExpression lowerEnd(QStringLiteral("^(?:>=\\s*([^\\s<>]+)|\\[\\s*([^,\\s]+)\\s*,\\s*\\))$"));
    const QRegularExpressionMatch match = lowerEnd.match(ranges.first().trimmed());
    return match.hasMatch() ? match.captured(1) + match.captured(2) : QString();
}

QString newerOf(const QString& one, const QString& other)
{
    return compareVersions(parseVersion(one), parseVersion(other)) < 0 ? other : one;
}

/** "0.16.10 or newer" for a range that only has a lower end, else the range as it is. */
QString rangeInWords(const QStringList& ranges)
{
    const QString least = leastOf(ranges);
    return least.isEmpty() ? ranges.join(QStringLiteral(" or ")) : QStringLiteral("%1 or newer").arg(least);
}

bool clearlyInside(bool maven, const QString& range, const QString& version)
{
    static const QRegularExpression plain(QStringLiteral("^[0-9]+(\\.[0-9]+)*$"));
    if (!plain.match(version).hasMatch())
        return false;
    if (maven) {
        static const QRegularExpression pieces(QStringLiteral("^\\s*[\\[(]\\s*([0-9.]*)\\s*(,\\s*([0-9.]*)\\s*)?[\\])]\\s*$"));
        return pieces.match(range).hasMatch() && mavenRangeAllows(range, version);
    }
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    static const QRegularExpression term(QStringLiteral("^(\\*|(>=|<=|>|<|=|~|\\^)?[0-9]+(\\.[0-9]+)*(\\.[xX*]|-)?)$"));
    const QStringList terms = range.split(spaces, Qt::SkipEmptyParts);
    return !terms.isEmpty() && std::all_of(terms.cbegin(), terms.cend(), [](const QString& one) { return term.match(one).hasMatch(); }) &&
           fabricRangeAllows(range, version);
}

QStringList rangesOf(const QJsonValue& value)
{
    if (value.isString())
        return { value.toString() };
    QStringList out;
    const QJsonArray list = value.toArray();
    for (const QJsonValue& item : list) {
        if (!item.isString())
            return {};  // Quilt's nested "any" and "all" objects: not read, so not judged
        out.append(item.toString());
    }
    return out;
}

/** Fabric reads its file leniently, and some have raw line breaks inside text. */
QJsonObject lenientObject(QByteArray contents)
{
    for (char& c : contents) {
        if (static_cast<unsigned char>(c) < 0x20)
            c = ' ';
    }
    return QJsonDocument::fromJson(contents).object();
}

bool fabricRangeAllows(const QString& range, const QString& version)
{
    const Version have = parseVersion(version);
    if (!have.valid())
        return true;
    static const QRegularExpression spaces(QStringLiteral("\\s+"));
    const QStringList terms = range.split(spaces, Qt::SkipEmptyParts);
    return std::all_of(terms.cbegin(), terms.cend(), [&](const QString& term) { return fabricTermAllows(term, have); });
}

bool mavenRangeAllows(const QString& range, const QString& version)
{
    const Version have = parseVersion(version);
    if (!have.valid())
        return true;
    static const QRegularExpression piece(QStringLiteral("([\\[(])\\s*([^,\\[\\]()]*?)\\s*(?:(,)\\s*([^,\\[\\]()]*?)\\s*)?([\\])])"));
    QRegularExpressionMatchIterator pieces = piece.globalMatch(range);
    // a version without brackets is only a recommendation to Maven, and Forge follows it
    if (!pieces.hasNext())
        return true;
    while (pieces.hasNext()) {
        const QRegularExpressionMatch match = pieces.next();
        const QString lowText = match.captured(2);
        const QString highText = match.captured(4);
        const Version low = parseVersion(lowText);
        const Version high = parseVersion(highText);
        if ((!lowText.isEmpty() && !low.valid()) || (!highText.isEmpty() && !high.valid()))
            return true;
        if (match.captured(3).isEmpty()) {
            // "[1.21.1]" is exactly that one
            if (!low.valid() || compareVersions(have, low) == 0)
                return true;
            continue;
        }
        const int fromLow = low.valid() ? compareVersions(have, low) : 1;
        const int toHigh = high.valid() ? compareVersions(have, high) : -1;
        const bool aboveLow = fromLow > 0 || (fromLow == 0 && match.captured(1) == QLatin1String("["));
        const bool belowHigh = toHigh < 0 || (toHigh == 0 && match.captured(5) == QLatin1String("]"));
        if (aboveLow && belowHigh)
            return true;
    }
    return false;
}

QStringList LoaderNeeds::fileNames()
{
    return { FabricFile, QuiltFile, ForgeFile, NeoForgeFile };
}

void LoaderNeeds::add(const QString& fileName, const QByteArray& contents)
{
    // a file with nothing to say is kept as an empty list: that it exists decides which one a loader reads
    if (fileName == FabricFile)
        byFile.insert(fileName, fabricNeeds(contents));
    else if (fileName == QuiltFile)
        byFile.insert(fileName, quiltNeeds(contents));
    else if (fileName == ForgeFile || fileName == NeoForgeFile)
        byFile.insert(fileName, tomlNeeds(contents));
}

QByteArray LoaderNeeds::toJson() const
{
    QJsonObject root;
    for (auto file = byFile.cbegin(); file != byFile.cend(); ++file) {
        QJsonArray list;
        for (const Need& need : file.value()) {
            QJsonObject object;
            object.insert(QLatin1String("id"), need.id);
            object.insert(QLatin1String("anyOf"), QJsonArray::fromStringList(need.anyOf));
            list.append(object);
        }
        root.insert(file.key(), list);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::optional<LoaderNeeds> LoaderNeeds::fromJson(const QByteArray& json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject())
        return std::nullopt;
    LoaderNeeds needs;
    const QJsonObject root = document.object();
    for (auto file = root.constBegin(); file != root.constEnd(); ++file) {
        QList<Need> list;
        const QJsonArray values = file.value().toArray();
        for (const QJsonValue& value : values) {
            const QJsonObject object = value.toObject();
            list.append(Need{ object.value(QLatin1String("id")).toString(), rangesOf(object.value(QLatin1String("anyOf"))) });
        }
        needs.byFile.insert(file.key(), list);
    }
    return needs;
}

// Forge and NeoForge let a few versions pass for the one before, where nothing changed for mods: a mod that wants a range
// this version is not in still loads when the older one is in it. From their VersionSupportMatrix, one for each loader.
static QString passesFor(const QString& id, const LoaderFacts& facts)
{
    struct Pass {
        Loader loader;
        const char* game;
        const char* minecraft;
        const char* build;
    };
    static constexpr Pass passes[]{
        { Loader::NeoForge, "1.21.8", "1.21.7", "21.7.26-beta" },
        { Loader::NeoForge, "1.21.1", "1.21", "21.0.166" },
        { Loader::Forge, "1.21.1", "1.21", "51.0.33" },
        { Loader::Forge, "1.20.1", nullptr, "47.1.79" },
        { Loader::Forge, "1.19.2", "1.19.1", "42.0.9" },
    };
    for (const Pass& pass : passes) {
        if (pass.loader == facts.loader && facts.minecraftVersion == QLatin1String(pass.game))
            return QString::fromLatin1(id == MinecraftId ? pass.minecraft : pass.build);
    }
    return QString();
}

std::optional<UnmetNeed> unmetNeed(const LoaderNeeds& needs, const LoaderFacts& facts)
{
    // the file this loader reads, picked the way the loader picks it
    QString file;
    switch (facts.loader) {
        case Loader::Vanilla:
            return std::nullopt;
        case Loader::Fabric:
            file = FabricFile;
            break;
        case Loader::Quilt:
            file = needs.byFile.contains(QuiltFile) ? QuiltFile : FabricFile;
            break;
        case Loader::Forge:
            file = ForgeFile;
            break;
        case Loader::NeoForge:
            file = needs.byFile.contains(NeoForgeFile) ? NeoForgeFile : ForgeFile;
            break;
    }

    const McVersion game = McVersion::parse(facts.minecraftVersion);
    const bool maven = facts.loader == Loader::Forge || facts.loader == Loader::NeoForge;
    const QList<LoaderNeeds::Need> list = needs.byFile.value(file);
    for (const LoaderNeeds::Need& need : list) {
        UnmetNeed unmet;
        if (need.id == MinecraftId) {
            // the loaders rename snapshots and pre-releases their own way, so only plain versions are judged
            if (game.isValid() && !game.isPreRelease()) {
                unmet.what = QStringLiteral("Minecraft");
                unmet.have = facts.minecraftVersion;
            }
        } else if (need.id == FabricLoaderId) {
            unmet.what = QStringLiteral("Fabric Loader");
            unmet.have = facts.loader == Loader::Quilt ? facts.standsInForFabric : facts.loaderVersion;
        } else if (need.id == QuiltLoaderId && facts.loader == Loader::Quilt) {
            unmet.what = QStringLiteral("Quilt Loader");
            unmet.have = facts.loaderVersion;
        } else if (need.id == ForgeId && facts.loader == Loader::Forge) {
            unmet.what = QStringLiteral("Forge");
            unmet.have = facts.loaderVersion;
        } else if (need.id == NeoForgeId && facts.loader == Loader::NeoForge) {
            unmet.what = QStringLiteral("NeoForge");
            unmet.have = facts.loaderVersion;
        }
        if (unmet.have.isEmpty() || need.anyOf.isEmpty())
            continue;
        const QString older = maven ? passesFor(need.id, facts) : QString();
        const bool allowed = std::any_of(need.anyOf.cbegin(), need.anyOf.cend(), [&](const QString& range) {
            return maven ? mavenRangeAllows(range, unmet.have) || (!older.isEmpty() && mavenRangeAllows(range, older)) : fabricRangeAllows(range, unmet.have);
        });
        if (!allowed) {
            unmet.wanted = rangeInWords(need.anyOf);
            unmet.ranges = need.anyOf;
            return unmet;
        }
    }
    return std::nullopt;
}

std::optional<QMap<QString, QByteArray>> readFromZip(const RangeReader& read, qint64 size, const QStringList& names, qint64 most, bool* whole,
                                                     QSet<QString>* codeFolders)
{
    QMap<QString, QByteArray> out;
    const auto cutShort = [whole] {
        if (whole)
            *whole = false;
    };
    if (size < 22) {
        cutShort();
        return out;
    }

    const qint64 tailAt = std::max<qint64>(0, size - MaxTail);
    const std::optional<QByteArray> tail = read(tailAt, size - tailAt);
    if (!tail)
        return std::nullopt;
    const qint64 end = tail->lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (end < 0 || end + 22 > tail->size()) {
        cutShort();
        return out;
    }
    const qint64 indexSize = le32(*tail, end + 12);
    const qint64 indexAt = le32(*tail, end + 16);
    if (indexSize < 46 || indexSize > MaxIndex || indexAt + indexSize > size) {
        cutShort();
        return out;
    }

    QByteArray index;
    if (indexAt >= tailAt) {
        index = tail->mid(indexAt - tailAt, indexSize);
    } else {
        const std::optional<QByteArray> fetched = read(indexAt, indexSize);
        if (!fetched)
            return std::nullopt;
        index = *fetched;
    }

    qint64 at = 0;
    // A folder's classes stand together, so most of them are the same folder as the one before.
    QString lastFolder;
    while (at + 46 <= index.size() && le32(index, at) == 0x02014b50) {
        const quint16 flags = le16(index, at + 8);
        const quint16 method = le16(index, at + 10);
        const qint64 packedSize = le32(index, at + 20);
        const qint64 plainSize = le32(index, at + 24);
        const qint64 nameSize = le16(index, at + 28);
        const qint64 extraSize = le16(index, at + 30);
        const qint64 commentSize = le16(index, at + 32);
        const qint64 fileAt = le32(index, at + 42);
        const QString name = QString::fromUtf8(index.mid(at + 46, nameSize));
        at += 46 + nameSize + extraSize + commentSize;

        if (codeFolders && name.endsWith(QLatin1String(".class")) && !name.startsWith(QLatin1String("META-INF/"))) {
            QStringView folder = QStringView(name).left(std::max<qsizetype>(0, name.lastIndexOf(QLatin1Char('/'))));
            qsizetype slash = -1;
            for (int part = 0; part < CodeFolderDepth && (slash = folder.indexOf(QLatin1Char('/'), slash + 1)) >= 0; ++part) {
                if (part == CodeFolderDepth - 1)
                    folder = folder.left(slash);
            }
            if (!folder.isEmpty() && folder != lastFolder) {
                lastFolder = folder.toString();
                codeFolders->insert(lastFolder);
            }
        }

        const bool readable = (method == 0 || method == 8) && (flags & 1) == 0 && plainSize <= most && packedSize <= most;
        if (!names.contains(name))
            continue;
        if (!readable || fileAt + 30 > size) {
            cutShort();
            continue;
        }
        // the file's own header can have a longer extra field than the index says, so a little more is asked for
        std::optional<QByteArray> entry = read(fileAt, std::min<qint64>(30 + nameSize + extraSize + 1024 + packedSize, size - fileAt));
        if (!entry)
            return std::nullopt;
        if (entry->size() < 30 || le32(*entry, 0) != 0x04034b50) {
            cutShort();
            continue;
        }
        const qint64 dataAt = 30 + le16(*entry, 26) + le16(*entry, 28);
        if (dataAt + packedSize > entry->size()) {
            entry = read(fileAt, std::min<qint64>(dataAt + packedSize, size - fileAt));
            if (!entry)
                return std::nullopt;
        }
        const QByteArray packed = entry->mid(dataAt, packedSize);
        if (packed.size() != packedSize) {
            cutShort();
            continue;
        }
        if (method == 0)
            out.insert(name, packed);
        else if (const std::optional<QByteArray> plain = inflated(packed, plainSize))
            out.insert(name, *plain);
        else
            cutShort();
    }
    // The index ends before its end: the rest of it is not readable.
    if (at < index.size())
        cutShort();
    return out;
}

}  // namespace Runtime
