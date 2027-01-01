// SPDX-License-Identifier: GPL-3.0-only
#include "ModSettings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

#include "KeptFile.h"
#include "minecraft/PlayersFiles.h"
#include "minecraft/runtime/ModCheck.h"

namespace ModConfig {

namespace {

// More than this is a list of something and no settings.
constexpr qint64 kLargest = 1024 * 1024;
constexpr int kMostFiles = 6000;
constexpr int kCopies = 10;

QString words(const char* text)
{
    return QCoreApplication::translate("ModConfig", text);
}

// "Sodium_Extra" and "sodium extra" are one name.
QString plain(const QString& text)
{
    QString out;
    for (const QChar c : text) {
        if (c.isLetterOrNumber())
            out += c.toLower();
        else if (!out.isEmpty() && !out.endsWith(QLatin1Char('-')))
            out += QLatin1Char('-');
    }
    if (out.endsWith(QLatin1Char('-')))
        out.chop(1);
    return out;
}

QString tight(QString text)
{
    return text.remove(QLatin1Char('-'));
}

// "create-client" and "create-client-1": what the loader puts behind the name of a mod.
QString withoutSide(QString stem)
{
    static const QStringList s_sides{ QStringLiteral("-client"), QStringLiteral("-common"), QStringLiteral("-server"), QStringLiteral("-startup"),
                                      QStringLiteral("-config"), QStringLiteral("-options"), QStringLiteral("-settings") };
    for (bool again = true; again;) {
        again = false;
        for (const QString& side : s_sides) {
            if (stem.endsWith(side) && stem.size() > side.size()) {
                stem.chop(side.size());
                again = true;
            }
        }
    }
    return stem;
}

// Things in the config folder that are read by people or by editors.
bool isText(const QString& path)
{
    static const QSet<QString> s_known{ QStringLiteral("txt"), QStringLiteral("yml"), QStringLiteral("yaml"), QStringLiteral("snbt"), QStringLiteral("conf"), QStringLiteral("ini") };
    return syntaxOf(path) != Syntax::None || s_known.contains(QFileInfo(path).suffix().toLower());
}

bool keepCopy(const QString& folder, const QString& name, const QByteArray& bytes)
{
    QDir dir(folder);
    if (!dir.mkpath(QStringLiteral(".")))
        return false;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss-zzz"));
    if (!KeptFile::save(dir.filePath(name + QLatin1Char('.') + stamp), bytes).isEmpty())
        return false;
    // By exact beginning and length: "a.toml" is not to clear away what belongs to "a.toml.extra".
    QStringList all;
    for (const QString& one : dir.entryList(QDir::Files, QDir::Name)) {
        if (one.startsWith(name + QLatin1Char('.')) && one.size() == name.size() + 1 + stamp.size())
            all.append(one);
    }
    while (all.size() > kCopies)
        dir.remove(all.takeFirst());
    return true;
}

}  // namespace

ModNames modNames(const QString& modsFolder)
{
    ModNames out;
    for (const Runtime::ModFile& file : Runtime::readModFolder(modsFolder)) {
        for (const auto& mods : file.says.mods) {
            for (const Runtime::ModSays& mod : mods) {
                if (!mod.id.isEmpty())
                    out.insert(mod.id, mod.name.isEmpty() ? titleOf(mod.id) : mod.name);
            }
        }
    }
    return out;
}

QString modOf(const QString& pathInConfig, const ModNames& mods)
{
    const QStringList parts = pathInConfig.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (qsizetype i = 0; i < parts.size(); i++) {
        QString stem = parts.at(i);
        if (i == parts.size() - 1)
            stem = QFileInfo(stem).completeBaseName();
        stem = plain(stem);
        const QString bare = withoutSide(stem);
        QString best;
        qsizetype length = 0;
        for (auto it = mods.constBegin(); it != mods.constEnd(); ++it) {
            for (const QString& name : { plain(it.key()), plain(it.value()) }) {
                // The whole name beats the start of one, and a longer start a shorter: "sodium-extra-options" is Sodium Extra's.
                const bool whole = !name.isEmpty() && (stem == name || bare == name || tight(bare) == tight(name));
                const bool starts = name.size() > 2 && stem.startsWith(name + QLatin1Char('-'));
                const qsizetype worth = whole ? 1000 + name.size() : starts ? name.size() : 0;
                if (worth > length || (worth > 0 && worth == length && it.key() < best)) {
                    length = worth;
                    best = it.key();
                }
            }
        }
        if (!best.isEmpty())
            return best;
    }
    return {};
}

std::shared_ptr<const File> readFile(const QString& path)
{
    QFile file(path);
    if (syntaxOf(path) == Syntax::None || file.size() > kLargest || !file.open(QIODevice::ReadOnly))
        return std::make_shared<const File>();
    return std::make_shared<const File>(File::parse(file.readAll(), syntaxOf(path)));
}

QList<Settings> read(const QString& gameRoot, const QString& instanceRoot, const ModNames& mods, const std::function<bool()>& stopped)
{
    const QHash<QString, QByteArray> pack = PlayersFiles::allAsBrought(instanceRoot);
    const QDir game(gameRoot);
    QList<Settings> out;
    QHash<QString, QString> owners;
    const auto take = [&](const QString& folder, const QString& world) {
        const QDir base(game.filePath(folder));
        QDirIterator it(base.path(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext() && out.size() < kMostFiles && !(stopped && stopped())) {
            const QString file = it.next();
            if (!isText(file) || it.fileInfo().size() > kLargest)
                continue;
            Settings one;
            one.file = file;
            one.shown = folder + QLatin1Char('/') + base.relativeFilePath(file);
            one.world = world;
            const QString inside = base.relativeFilePath(file);
            one.modId = modOf(inside, mods);
            if (one.modId.isEmpty()) {
                const QString first = inside.section(QLatin1Char('/'), 0, 0);
                one.owner = titleOf(inside.contains(QLatin1Char('/')) ? first : withoutSide(QFileInfo(first).completeBaseName()));
            } else {
                one.owner = mods.value(one.modId);
            }
            one.read = readFile(file);
            if (const auto brought = pack.constFind(one.shown); brought != pack.constEnd())
                one.brought = std::make_shared<const File>(File::parse(*brought, syntaxOf(file)));
            out.append(one);
        }
    };
    take(QStringLiteral("config"), {});
    // What a new world starts with.
    take(QStringLiteral("defaultconfigs"), {});
    for (const QString& world : QDir(game.filePath(QStringLiteral("saves"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        take(QStringLiteral("saves/%1/serverconfig").arg(world), world);

    std::ranges::stable_sort(out, [](const Settings& a, const Settings& b) {
        const int owner = QString::localeAwareCompare(a.owner, b.owner);
        if (owner != 0)
            return owner < 0;
        if (a.modId != b.modId)
            return a.modId < b.modId;
        if (a.world != b.world)
            return a.world < b.world;
        return a.shown < b.shown;
    });
    return out;
}

Original originalOf(const Settings& settings, const Value& value)
{
    if (value.kind == Kind::Other || value.remark)
        return {};
    // A pack chose its settings on purpose, so going back means going back to those.
    if (settings.brought) {
        if (const Value* was = settings.brought->find(value.key()); was && was->kind == value.kind)
            return { Original::Of::Pack, was->text };
    }
    return value.fallback ? Original{ Original::Of::Mod, *value.fallback } : Original{};
}

bool isChanged(const Settings& settings, const Value& value)
{
    const Original original = originalOf(settings, value);
    if (original.of == Original::Of::Nobody)
        return false;
    if (value.kind == Kind::Whole || value.kind == Kind::Decimal)
        return value.text.toDouble() != original.text.toDouble();
    return value.text != original.text;
}

Saved write(const QString& path, const QString& key, const QString& input, const QString& copyTo)
{
    Saved out;
    KeptFile::State state{};
    const auto bytes = KeptFile::bytesOf(path, &state);
    if (!bytes) {
        out.problem = state == KeptFile::State::Missing ? words(QT_TRANSLATE_NOOP("ModConfig", "The file is no longer there."))
                                                        : words(QT_TRANSLATE_NOOP("ModConfig", "The file could not be read."));
        return out;
    }
    const File::Changed changed = File::parse(*bytes, syntaxOf(path)).with(key, input);
    if (!changed.ok()) {
        out.problem = changed.problem;
        return out;
    }
    out.before = *bytes;
    out.after = changed.bytes;
    if (out.before != out.after) {
        if (!copyTo.isEmpty() && !keepCopy(copyTo, QFileInfo(path).fileName(), *bytes)) {
            out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "Nothing was changed, because the copy to go back to could not be made."));
            return out;
        }
        if (!KeptFile::save(path, out.after).isEmpty()) {
            out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "The file could not be written."));
            return out;
        }
    }
    out.ok = true;
    return out;
}

Saved takeBack(const QString& path, const Saved& saved)
{
    Saved out;
    KeptFile::State state{};
    const auto bytes = KeptFile::bytesOf(path, &state);
    if (!bytes || *bytes != saved.after) {
        out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "The file has changed since, so it was left as it is."));
        return out;
    }
    out.before = saved.after;
    out.after = saved.before;
    out.ok = KeptFile::save(path, out.after).isEmpty();
    if (!out.ok)
        out.problem = words(QT_TRANSLATE_NOOP("ModConfig", "The file could not be written."));
    return out;
}

}  // namespace ModConfig
