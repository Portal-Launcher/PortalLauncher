// SPDX-License-Identifier: GPL-3.0-only
#include "minecraft/sync/SyncAccount.h"

#include <QStringList>

#include <algorithm>

#include "minecraft/sync/SyncRules.h"

namespace Sync::OnAccount {

namespace {

const QString kOptiFine = QStringLiteral("of|");
// A game with hundreds of mods has some thousand key binds. Together with the times this stays far below what a document may hold.
constexpr int kMostFields = 3000;
constexpr int kLongestKey = 200;

bool plain(const QString& text, int most)
{
    return !text.isEmpty() && text.size() <= most && std::none_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() < 0x20 || c.unicode() == 0x7f; });
}

}  // namespace

QString fieldOf(const QString& file, const QString& key)
{
    if (!followsPlayer(file, key) || !plain(key, kLongestKey))
        return {};
    return file == Files::OptiFine ? kOptiFine + key : key;
}

QJsonObject fields(const QList<SharedValue>& values, Categories categories)
{
    QJsonObject out;
    for (const SharedValue& one : values) {
        const QString field = fieldOf(one.file, one.key);
        if (field.isEmpty() || !categories.testFlag(categoryFor(one.file, one.key)) || !canStandInFile(one.value.value))
            continue;
        out.insert(field, one.value.value);
        if (out.size() >= kMostFields)
            break;
    }
    return out;
}

QList<SharedValue> values(const QJsonObject& fields, const QJsonObject& at, const QStringList& names, const QString& sourceName, const QDateTime& now)
{
    QList<SharedValue> out;
    for (const QString& field : names) {
        const QJsonValue value = fields.value(field);
        const bool optiFine = field.startsWith(kOptiFine);
        const QString file = optiFine ? Files::OptiFine : Files::Options;
        const QString key = optiFine ? field.mid(kOptiFine.size()) : field;
        if (!value.isString() || fieldOf(file, key) != field || key.contains(QLatin1Char(':')) || !canStandInFile(value.toString()))
            continue;
        SharedValue one;
        one.file = file;
        one.key = key;
        one.value.value = value.toString();
        one.value.sourceId = AccountSource;
        one.value.sourceName = sourceName;
        one.value.updatedAt = std::min(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(std::max(0.0, at.value(field).toDouble()))), now).toUTC();
        out.append(one);
    }
    return out;
}

QStringList differing(const QJsonObject& here, const QJsonObject& there, const QJsonObject& declined)
{
    QStringList out;
    for (auto it = there.begin(); it != there.end(); ++it) {
        if (here.value(it.key()) != it.value() && !(declined.contains(it.key()) && declined.value(it.key()) == it.value()))
            out.append(it.key());
    }
    return out;
}

QString serverField(const QString& address)
{
    return address.trimmed().toLower();
}

QJsonObject serverFields(const QList<ServersDat::Entry>& servers, const QSet<QString>& seen)
{
    QJsonObject out;
    for (const QString& address : seen)
        out.insert(address, QJsonValue::Null);
    int n = 0;
    for (const ServersDat::Entry& one : servers) {
        const QString field = serverField(one.address);
        // The same address twice in the list: the first is the one the player sees first.
        if (one.hidden || !plain(field, 255) || (out.contains(field) && !out.value(field).isNull()))
            continue;
        if (++n > kMostServers)
            break;
        out.insert(field, QJsonObject{ { QStringLiteral("name"), one.name.left(100) }, { QStringLiteral("address"), one.address.trimmed() } });
    }
    return out;
}

QList<ServersDat::Entry> serversToAdd(const QJsonObject& changed)
{
    QList<ServersDat::Entry> out;
    for (auto it = changed.begin(); it != changed.end() && out.size() < kMostServers; ++it) {
        const QJsonObject one = it.value().toObject();
        const QString address = one.value(QStringLiteral("address")).toString().trimmed();
        const QString name = one.value(QStringLiteral("name")).toString().left(100);
        if (!plain(address, 255) || address.contains(QLatin1Char(' ')) || serverField(address) != it.key() || (!name.isEmpty() && !plain(name, 100)))
            continue;
        ServersDat::Entry entry;
        entry.name = name.isEmpty() ? address : name;
        entry.address = address;
        out.append(entry);
    }
    return out;
}

}  // namespace Sync::OnAccount
