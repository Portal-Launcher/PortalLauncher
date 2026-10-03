// SPDX-License-Identifier: GPL-3.0-only
#include "ShellStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace Portal {

Store::Store(const QString& path, QObject* parent) : QObject(parent), m_path(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, &Store::flush);
    load();
}

Store::~Store()
{
    flush();
}

void Store::load()
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();

    for (const auto& id : root["pinned"].toArray())
        m_pinned.insert(id.toString());

    const QJsonObject covers = root["covers"].toObject();
    for (auto it = covers.begin(); it != covers.end(); ++it)
        m_covers.insert(it.key(), it.value().toString());

    const QJsonObject groups = root["groups"].toObject();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        const QJsonObject g = it.value().toObject();
        m_groups.insert(it.key(), { g["icon"].toString(), g["color"].toString() });
    }

    const QJsonObject details = root["details"].toObject();
    for (auto it = details.begin(); it != details.end(); ++it) {
        const QJsonObject d = it.value().toObject();
        Details out;
        out.mcVersion = d["mc"].toString();
        out.loader = d["loader"].toString();
        out.loaderVersion = d["loaderVersion"].toString();
        out.modCount = d["mods"].toInt();
        out.stamp = static_cast<qint64>(d["stamp"].toDouble());
        out.screenshot = d["shot"].toString();
        out.shotColor = d["shotColor"].toString();
        m_details.insert(it.key(), out);
    }

    m_misc = root["misc"].toObject();
}

void Store::flush()
{
    if (!m_dirty)
        return;
    m_dirty = false;
    m_saveTimer.stop();

    QJsonObject root;

    QJsonArray pinned;
    for (const QString& id : m_pinned)
        pinned.append(id);
    root["pinned"] = pinned;

    QJsonObject covers;
    for (auto it = m_covers.begin(); it != m_covers.end(); ++it)
        covers.insert(it.key(), it.value());
    root["covers"] = covers;

    QJsonObject groups;
    for (auto it = m_groups.begin(); it != m_groups.end(); ++it)
        groups.insert(it.key(), QJsonObject{ { "icon", it->icon }, { "color", it->color } });
    root["groups"] = groups;

    QJsonObject details;
    for (auto it = m_details.begin(); it != m_details.end(); ++it) {
        details.insert(it.key(), QJsonObject{ { "mc", it->mcVersion },
                                              { "loader", it->loader },
                                              { "loaderVersion", it->loaderVersion },
                                              { "mods", it->modCount },
                                              { "stamp", static_cast<double>(it->stamp) },
                                              { "shot", it->screenshot },
                                              { "shotColor", it->shotColor } });
    }
    root["details"] = details;
    root["misc"] = m_misc;

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    file.commit();
}

void Store::touch()
{
    m_dirty = true;
    m_saveTimer.start();
}

void Store::setPinned(const QString& id, bool pinned)
{
    if (pinned == m_pinned.contains(id))
        return;
    if (pinned)
        m_pinned.insert(id);
    else
        m_pinned.remove(id);
    touch();
}

void Store::setCover(const QString& id, const QString& pathOrKey)
{
    if (pathOrKey.isEmpty())
        m_covers.remove(id);
    else
        m_covers.insert(id, pathOrKey);
    touch();
}

void Store::setGroupStyle(const QString& group, const GroupStyle& style)
{
    m_groups.insert(group, style);
    touch();
}

void Store::renameGroup(const QString& from, const QString& to)
{
    if (!m_groups.contains(from))
        return;
    const GroupStyle style = m_groups.take(from);
    if (!to.isEmpty())
        m_groups.insert(to, style);
    touch();
}

void Store::setDetails(const QString& id, const Details& details)
{
    m_details.insert(id, details);
    touch();
}

void Store::setValue(const QString& key, const QJsonValue& value)
{
    m_misc.insert(key, value);
    touch();
}

void Store::forget(const QString& id)
{
    m_pinned.remove(id);
    m_covers.remove(id);
    m_details.remove(id);
    touch();
}

}  // namespace Portal
