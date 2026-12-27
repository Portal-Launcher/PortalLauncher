// SPDX-License-Identifier: GPL-3.0-only
#include "WardrobeFile.h"

#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Wardrobe {

WardrobeFile::WardrobeFile(const QString& path, QObject* parent) : QObject(parent), m_path(path), m_file(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { flush(); });
    load();
}

WardrobeFile::~WardrobeFile()
{
    flush();
}

void WardrobeFile::load()
{
    const auto data = m_file.read();
    if (data && !takeIn(*data))
        damaged();
    else if (m_file.state() == KeptFile::State::Unreadable)
        m_saveTimer.start(2000);
}

void WardrobeFile::damaged()
{
    m_file.damaged();
    m_setAside = m_file.keptAs();
    qWarning() << "The wardrobe file" << m_path << "is not valid; starting empty."
               << (m_setAside.isEmpty() ? "The old file could not be kept." : "The old file is kept as " + m_setAside);
}

// False when the data is not a JSON object at all. A file with odd entries is read as far as it makes sense.
bool WardrobeFile::takeIn(const QByteArray& data)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();

    if (root["version"].toInt(0) > FormatVersion) {
        // Written by a newer launcher. What is understood is used, but the next save drops the rest, so keep a copy.
        const QString target = m_path + QStringLiteral(".newer");
        QFile::remove(target);
        if (QFile::copy(m_path, target))
            m_setAside = target;
    }

    if (m_outfits.isEmpty())
        m_outfits = root["outfits"].toArray();

    const QJsonObject origins = root["origins"].toObject();
    for (auto it = origins.begin(); it != origins.end(); ++it) {
        if (!it.value().toString().isEmpty() && !m_origins.contains(it.key()))
            m_origins.insert(it.key(), it.value().toString());
    }
    if (!m_wayBackSaid)
        m_wayBack = { root["wayBack"]["skin"].toString(), root["wayBack"]["before"].toString() };
    return true;
}

QByteArray WardrobeFile::serialize() const
{
    QJsonObject origins;
    for (auto it = m_origins.begin(); it != m_origins.end(); ++it)
        origins[it.key()] = it.value();

    QJsonObject root;
    root["version"] = FormatVersion;
    if (!m_outfits.isEmpty())
        root["outfits"] = m_outfits;
    root["origins"] = origins;
    if (!m_wayBack.skin.isEmpty())
        root["wayBack"] = QJsonObject{ { "skin", m_wayBack.skin }, { "before", m_wayBack.before } };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool WardrobeFile::flush()
{
    m_saveTimer.stop();
    const bool wasUnread = m_file.state() == KeptFile::State::Unreadable;
    if (!m_dirty && !wasUnread)
        return true;
    const auto merge = [this](const QByteArray& data) {
        if (!takeIn(data))
            damaged();
        return true;
    };
    if (!(m_dirty ? m_file.ready(merge) : m_file.tryAgain(merge))) {
        m_saveTimer.start(5000);
        return false;
    }
    if (wasUnread)
        emit readLate();
    if (!m_dirty)
        return true;
    if (const QString why = m_file.write(serialize()); !why.isEmpty()) {
        qWarning() << "Could not write the wardrobe file" << m_path << ":" << why;
        // Try again in a while; the changes are still in memory.
        m_saveTimer.start(5000);
        return false;
    }
    m_dirty = false;
    return true;
}

void WardrobeFile::touch()
{
    m_dirty = true;
    m_saveTimer.start(400);
}

void WardrobeFile::skinRenamed(const QString& from, const QString& to)
{
    if (from == to)
        return;
    bool any = false;
    if (m_origins.contains(from)) {
        m_origins.insert(to, m_origins.take(from));
        any = true;
    }
    if (m_wayBack.skin == from) {
        m_wayBack.skin = to;
        any = true;
    }
    if (any)
        touch();
}

void WardrobeFile::skinRemoved(const QString& name)
{
    if (m_origins.remove(name))
        touch();
}

void WardrobeFile::setOrigin(const QString& skin, const QString& origin)
{
    if (m_origins.value(skin) == origin)
        return;
    if (origin.isEmpty())
        m_origins.remove(skin);
    else
        m_origins.insert(skin, origin);
    touch();
}

void WardrobeFile::wore(const QString& skin, const QString& before)
{
    if (m_wayBack.skin == skin && (before.isEmpty() || m_wayBack.before == before))
        return;
    m_wayBackSaid = true;
    m_wayBack = before.isEmpty() ? WayBack{} : WayBack{ skin, before };
    touch();
}

}  // namespace Wardrobe
