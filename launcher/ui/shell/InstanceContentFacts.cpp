// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceContentFacts.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QUrl>

#include <algorithm>

namespace Portal::ContentFacts {

namespace {

QString cleanPath(QString path)
{
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (path.startsWith(QLatin1Char('/')))
        path.remove(0, 1);
    if (path.endsWith(QLatin1String(".disabled")))
        path.chop(9);
    return path.toLower();
}

void addOverrides(PackFiles& pack, const QByteArray& overrides)
{
    for (const QByteArray& line : overrides.split('\n')) {
        const QString path = cleanPath(QString::fromUtf8(line).trimmed());
        if (!path.isEmpty())
            pack.paths.insert(path);
    }
}

// The line of options.txt that holds a key, as (start of the value, length of the value); -1 when it is not there.
QPair<qsizetype, qsizetype> valueOf(const QString& options, const QString& key)
{
    qsizetype at = 0;
    while (at < options.size()) {
        qsizetype end = options.indexOf(QLatin1Char('\n'), at);
        if (end < 0)
            end = options.size();
        if (QStringView(options).mid(at, end - at).startsWith(key + QLatin1Char(':'))) {
            const qsizetype from = at + key.size() + 1;
            qsizetype to = end;
            if (to > from && options.at(to - 1) == QLatin1Char('\r'))
                to--;
            return { from, to - from };
        }
        at = end + 1;
    }
    return { -1, 0 };
}

QStringList listOf(const QString& options, const QString& key)
{
    const auto where = valueOf(options, key);
    if (where.first < 0)
        return {};
    QStringList out;
    for (const QJsonValue& value : QJsonDocument::fromJson(options.mid(where.first, where.second).toUtf8()).array())
        out.append(value.toString());
    return out;
}

// "file/Name.zip" in every version since 1.13; just "Name.zip" before that.
QString fileOf(const QString& entry)
{
    if (entry.startsWith(QLatin1String("file/")))
        return entry.mid(5);
    if (!entry.contains(QLatin1Char('/')) && entry.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive))
        return entry;
    return {};
}

QString propertyOf(const QString& text, const QString& key)
{
    for (const QString& raw : text.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1Char('#')))
            continue;
        const qsizetype cut = line.indexOf(QLatin1Char('='));
        if (cut > 0 && line.left(cut).trimmed() == key)
            return line.mid(cut + 1).trimmed();
    }
    return {};
}

}  // namespace

bool isPlatform(const QString& modId)
{
    static const QSet<QString> known = { QStringLiteral("minecraft"),    QStringLiteral("java"),        QStringLiteral("forge"),
                                         QStringLiteral("neoforge"),     QStringLiteral("fml"),         QStringLiteral("javafml"),
                                         QStringLiteral("fabricloader"), QStringLiteral("fabric-loader"), QStringLiteral("quilt_loader"),
                                         QStringLiteral("quilt_base"),   QStringLiteral("liteloader"),  QStringLiteral("mixinextras") };
    return known.contains(modId.toLower());
}

Links link(const QList<Mod>& mods)
{
    Links out;
    // Several files may call themselves the same thing; the one that is switched on speaks for the id.
    QHash<QString, QList<const Mod*>> byId;
    for (const Mod& mod : mods) {
        if (!mod.modId.isEmpty())
            byId[mod.modId.toLower()].append(&mod);
    }
    for (auto it = byId.cbegin(); it != byId.cend(); ++it) {
        QList<const Mod*> on;
        for (const Mod* mod : it.value()) {
            if (mod->enabled)
                on.append(mod);
        }
        for (qsizetype i = 0; i < on.size(); i++) {
            if (on.size() > 1)
                out.sameAs.insert(on.at(i)->key, on.at(i == 0 ? 1 : 0)->key);
        }
    }
    for (const Mod& mod : mods) {
        QSet<QString> seen;
        for (const QString& wanted : mod.needs) {
            const QString id = wanted.toLower();
            if (id.isEmpty() || id == mod.modId.toLower() || isPlatform(id) || seen.contains(id))
                continue;
            seen.insert(id);
            const QList<const Mod*> have = byId.value(id);
            if (have.isEmpty()) {
                out.elsewhere[mod.key].append(wanted);
                continue;
            }
            const Mod* pick = have.first();
            for (const Mod* candidate : have) {
                if (candidate->enabled) {
                    pick = candidate;
                    break;
                }
            }
            out.needs[mod.key].append(pick->key);
            out.neededBy[pick->key].append(mod.key);
            if (mod.enabled && !pick->enabled)
                out.needsOff[mod.key].append(pick->key);
        }
    }
    return out;
}

PackFiles modrinthPack(const QByteArray& indexJson, const QByteArray& overrides)
{
    PackFiles out;
    const QJsonObject index = QJsonDocument::fromJson(indexJson).object();
    if (!index.contains(QLatin1String("files")))
        return out;
    out.known = true;
    static const QRegularExpression project(QStringLiteral("/data/([^/]+)/versions/"));
    for (const QJsonValue& value : index.value(QLatin1String("files")).toArray()) {
        const QJsonObject file = value.toObject();
        const QString path = cleanPath(file.value(QLatin1String("path")).toString());
        if (!path.isEmpty())
            out.paths.insert(path);
        for (const QJsonValue& download : file.value(QLatin1String("downloads")).toArray()) {
            const auto match = project.match(QUrl(download.toString()).path());
            if (match.hasMatch())
                out.projects.insert(match.captured(1));
        }
    }
    addOverrides(out, overrides);
    return out;
}

PackFiles flamePack(const QByteArray& manifestJson, const QByteArray& overrides)
{
    PackFiles out;
    const QJsonObject manifest = QJsonDocument::fromJson(manifestJson).object();
    if (!manifest.contains(QLatin1String("files")))
        return out;
    out.known = true;
    for (const QJsonValue& value : manifest.value(QLatin1String("files")).toArray()) {
        const int project = value.toObject().value(QLatin1String("projectID")).toInt();
        if (project > 0)
            out.projects.insert(QString::number(project));
    }
    addOverrides(out, overrides);
    return out;
}

bool fromPack(const PackFiles& pack, const QString& path, const QString& project)
{
    if (!pack.known)
        return false;
    return (!project.isEmpty() && pack.projects.contains(project)) || pack.paths.contains(cleanPath(path));
}

GameText::GameText(const QByteArray& bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    text = decoder(bytes);
    if (decoder.hasError()) {
        utf8 = false;
        text = QString::fromLatin1(bytes);
    }
}

std::optional<QByteArray> GameText::bytesOf(const QString& changed) const
{
    if (utf8)
        return changed.toUtf8();
    if (std::ranges::any_of(changed, [](QChar letter) { return letter.unicode() > 0xFF; }))
        return std::nullopt;
    return changed.toLatin1();
}

QStringList resourcePackOrder(const QString& options)
{
    QStringList out;
    for (const QString& entry : listOf(options, QStringLiteral("resourcePacks"))) {
        const QString file = fileOf(entry);
        if (!file.isEmpty())
            out.append(file);
    }
    return out;
}

QString withResourcePackOrder(const QString& options, const QStringList& files)
{
    const QString key = QStringLiteral("resourcePacks");
    const QStringList before = listOf(options, key);
    // Built-in packs stay where they are, in front; and file names keep the shape this version of the game writes.
    QJsonArray next;
    bool bare = false;
    bool anyFile = false;
    for (const QString& entry : before) {
        const QString file = fileOf(entry);
        if (file.isEmpty()) {
            next.append(entry);
        } else {
            anyFile = true;
            bare = bare || !entry.startsWith(QLatin1String("file/"));
        }
    }
    if (!anyFile) {
        // With no file pack listed yet the data version tells: "file/" came in 17w43a (1444),
        // and games before 1.9 wrote no version line at all.
        const auto version = valueOf(options, QStringLiteral("version"));
        bool known = false;
        const int data = version.first < 0 ? 0 : QStringView(options).mid(version.first, version.second).trimmed().toInt(&known);
        bare = version.first < 0 ? valueOf(options, key).first >= 0 : known && data < 1444;
    }
    for (const QString& file : files)
        next.append(bare ? file : QStringLiteral("file/") + file);
    const QString line = QString::fromUtf8(QJsonDocument(next).toJson(QJsonDocument::Compact));

    const auto where = valueOf(options, key);
    if (where.first < 0) {
        QString out = options;
        if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n')))
            out.append(QLatin1Char('\n'));
        return out + key + QLatin1Char(':') + line + QLatin1Char('\n');
    }
    QString out = options;
    out.replace(where.first, where.second, line);

    // A pack the game had marked as made for another version keeps that mark only while it is selected.
    const QString other = QStringLiteral("incompatibleResourcePacks");
    const auto marked = valueOf(out, other);
    if (marked.first >= 0) {
        QJsonArray kept;
        for (const QString& entry : listOf(out, other)) {
            const QString file = fileOf(entry);
            if (file.isEmpty() || files.contains(file))
                kept.append(entry);
        }
        out.replace(marked.first, marked.second, QString::fromUtf8(QJsonDocument(kept).toJson(QJsonDocument::Compact)));
    }
    return out;
}

QString irisShader(const QString& properties)
{
    if (propertyOf(properties, QStringLiteral("enableShaders")) == QLatin1String("false"))
        return {};
    return propertyOf(properties, QStringLiteral("shaderPack"));
}

QString optifineShader(const QString& optionsShaders)
{
    const QString pack = propertyOf(optionsShaders, QStringLiteral("shaderPack"));
    return pack == QLatin1String("OFF") || pack == QLatin1String("(internal)") ? QString() : pack;
}

}  // namespace Portal::ContentFacts
