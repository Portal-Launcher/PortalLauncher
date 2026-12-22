// SPDX-License-Identifier: GPL-3.0-only
#include "ModGroups.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "FileSystem.h"
#include "minecraft/mod/Mod.h"
#include "modplatform/ModIndex.h"

namespace {
const char* FILE_NAME = "mod-groups.json";

QString fileKey(const QString& fileName)
{
    QString name = fileName;
    if (name.endsWith(QLatin1String(".disabled")))
        name.chop(9);
    return QStringLiteral("file:") + name;
}
}  // namespace

QString ModGroups::filePath(const QString& instanceRoot)
{
    return FS::PathCombine(instanceRoot, FILE_NAME);
}

void ModGroups::setInstanceRoot(const QString& instanceRoot)
{
    m_file = KeptFile(filePath(instanceRoot), QObject::tr("It could not be read, so the mods show without their groups."));
    m_groupByKey.clear();
}

bool ModGroups::load()
{
    m_groupByKey.clear();
    const auto data = m_file.read();
    if (!data)
        return false;
    if (parse(*data))
        return true;
    m_file.damaged();
    return false;
}

// Under what is here already.
bool ModGroups::parse(const QByteArray& data)
{
    QJsonParseError err{};
    const auto doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const auto groups = doc.object().value("groups").toObject();
    for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
        for (const auto& key : it.value().toArray()) {
            const QString k = key.toString();
            if (!k.isEmpty() && !m_groupByKey.contains(k))
                m_groupByKey.insert(k, it.key());
        }
    }
    return true;
}

bool ModGroups::save()
{
    if (m_file.path().isEmpty() || !m_file.ready([this](const QByteArray& data) { return parse(data); }))
        return false;
    if (m_groupByKey.isEmpty())
        return m_file.remove().isEmpty();
    QHash<QString, QJsonArray> members;
    for (auto it = m_groupByKey.constBegin(); it != m_groupByKey.constEnd(); ++it)
        members[it.value()].append(it.key());
    QJsonObject groups;
    for (auto it = members.constBegin(); it != members.constEnd(); ++it)
        groups.insert(it.key(), it.value());
    QJsonObject root;
    root.insert("formatVersion", 1);
    root.insert("groups", groups);

    return m_file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)).isEmpty();
}

QStringList ModGroups::keysFor(const Mod& mod)
{
    QStringList keys;
    if (auto meta = mod.metadata(); meta && meta->isValid())
        keys.append(QString::fromUtf8(ModPlatform::ProviderCapabilities::name(meta->provider)) + ':' + meta->projectId.toString());
    keys.append(fileKey(mod.fileinfo().fileName()));
    return keys;
}

QStringList ModGroups::groupNames() const
{
    QStringList names;
    for (const auto& group : m_groupByKey)
        if (!names.contains(group))
            names.append(group);
    names.sort(Qt::CaseInsensitive);
    return names;
}

QString ModGroups::groupOf(const Mod& mod) const
{
    return groupOf(keysFor(mod));
}

QString ModGroups::groupOf(const QStringList& keys) const
{
    for (const auto& key : keys) {
        auto it = m_groupByKey.constFind(key);
        if (it != m_groupByKey.constEnd())
            return *it;
    }
    return {};
}

int ModGroups::countIn(const QString& group) const
{
    int n = 0;
    for (const auto& g : m_groupByKey)
        if (g == group)
            n++;
    return n;
}

void ModGroups::assign(const Mod& mod, const QString& group)
{
    const auto keys = keysFor(mod);
    for (const auto& key : keys)
        m_groupByKey.remove(key);
    if (!group.trimmed().isEmpty())
        m_groupByKey.insert(keys.first(), group.trimmed());
}

void ModGroups::renameGroup(const QString& from, const QString& to)
{
    const QString target = to.trimmed();
    if (from == target || target.isEmpty())
        return;
    for (auto it = m_groupByKey.begin(); it != m_groupByKey.end(); ++it)
        if (it.value() == from)
            it.value() = target;
}

void ModGroups::deleteGroup(const QString& group)
{
    for (auto it = m_groupByKey.begin(); it != m_groupByKey.end();) {
        if (it.value() == group)
            it = m_groupByKey.erase(it);
        else
            ++it;
    }
}
