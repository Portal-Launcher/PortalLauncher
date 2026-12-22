// SPDX-License-Identifier: GPL-3.0-only
#include "ModLoadouts.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "FileSystem.h"

QString ModLoadouts::filePath(const QString& instanceRoot)
{
    return FS::PathCombine(instanceRoot, "mod-loadouts.json");
}

void ModLoadouts::setInstanceRoot(const QString& instanceRoot)
{
    m_file = KeptFile(filePath(instanceRoot), QObject::tr("It could not be read, so the saved mod sets are not there."));
}

bool ModLoadouts::load()
{
    m_enabledKeysByName.clear();
    m_knownKeysByName.clear();
    const auto data = m_file.read();
    if (!data)
        return false;
    if (parse(*data))
        return true;
    m_file.damaged();
    return false;
}

// Under what is here already.
bool ModLoadouts::parse(const QByteArray& data)
{
    const auto doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const auto root = doc.object();
    const auto loadouts = root.value("loadouts").toObject();
    for (auto it = loadouts.constBegin(); it != loadouts.constEnd(); ++it) {
        if (m_enabledKeysByName.contains(it.key()))
            continue;
        const auto obj = it.value().toObject();
        QSet<QString> enabled;
        for (const auto& value : obj.value("enabled").toArray())
            enabled.insert(value.toString());
        QSet<QString> known;
        for (const auto& value : obj.value("known").toArray())
            known.insert(value.toString());
        m_enabledKeysByName.insert(it.key(), enabled);
        m_knownKeysByName.insert(it.key(), known);
    }
    return true;
}

bool ModLoadouts::save()
{
    if (!m_file.ready([this](const QByteArray& data) { return parse(data); }))
        return false;
    QJsonObject loadouts;
    for (auto it = m_enabledKeysByName.constBegin(); it != m_enabledKeysByName.constEnd(); ++it) {
        QJsonObject obj;
        QStringList enabled(it.value().begin(), it.value().end());
        enabled.sort();
        obj["enabled"] = QJsonArray::fromStringList(enabled);
        QStringList known(m_knownKeysByName.value(it.key()).begin(), m_knownKeysByName.value(it.key()).end());
        known.sort();
        obj["known"] = QJsonArray::fromStringList(known);
        loadouts[it.key()] = obj;
    }
    QJsonObject root;
    root["format"] = 1;
    root["loadouts"] = loadouts;
    return m_file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)).isEmpty();
}

QStringList ModLoadouts::loadoutNames() const
{
    QStringList names = m_enabledKeysByName.keys();
    names.sort(Qt::CaseInsensitive);
    return names;
}

void ModLoadouts::capture(const QString& name, const QList<QStringList>& enabledModKeys, const QList<QStringList>& allModKeys)
{
    QSet<QString> enabled;
    for (const auto& keys : enabledModKeys)
        for (const auto& key : keys)
            enabled.insert(key);
    QSet<QString> known;
    for (const auto& keys : allModKeys)
        for (const auto& key : keys)
            known.insert(key);
    m_enabledKeysByName.insert(name, enabled);
    m_knownKeysByName.insert(name, known);
}

bool ModLoadouts::isEnabledIn(const QString& name, const QStringList& keys) const
{
    const auto& enabled = m_enabledKeysByName.value(name);
    for (const auto& key : keys)
        if (enabled.contains(key))
            return true;
    return false;
}

bool ModLoadouts::knowsMod(const QString& name, const QStringList& keys) const
{
    const auto& known = m_knownKeysByName.value(name);
    for (const auto& key : keys)
        if (known.contains(key))
            return true;
    return false;
}

void ModLoadouts::rename(const QString& from, const QString& to)
{
    if (!m_enabledKeysByName.contains(from) || from == to)
        return;
    m_enabledKeysByName.insert(to, m_enabledKeysByName.take(from));
    m_knownKeysByName.insert(to, m_knownKeysByName.take(from));
}

void ModLoadouts::remove(const QString& name)
{
    m_enabledKeysByName.remove(name);
    m_knownKeysByName.remove(name);
}
