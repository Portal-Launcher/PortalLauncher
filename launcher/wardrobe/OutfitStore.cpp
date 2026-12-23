// SPDX-License-Identifier: GPL-3.0-only
#include "OutfitStore.h"

#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Wardrobe {

OutfitStore::OutfitStore(const QString& path, QObject* parent) : QObject(parent), m_path(path), m_file(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { flush(); });
    load();
}

OutfitStore::~OutfitStore()
{
    flush();
}

void OutfitStore::load()
{
    const auto data = m_file.read();
    if (data && !takeIn(*data))
        damaged();
    else if (m_file.state() == KeptFile::State::Unreadable)
        m_saveTimer.start(2000);
}

void OutfitStore::damaged()
{
    m_file.damaged();
    m_setAside = m_file.keptAs();
    qWarning() << "The wardrobe file" << m_path << "is not valid; starting empty."
               << (m_setAside.isEmpty() ? "The old file could not be kept." : "The old file is kept as " + m_setAside);
}

// False when the data is not a JSON object at all. A file with odd entries is
// read as far as it makes sense: an outfit that lacks a name or a skin is skipped.
bool OutfitStore::takeIn(const QByteArray& data)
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

    for (const QJsonValue& value : root["outfits"].toArray()) {
        const QJsonObject o = value.toObject();
        Outfit outfit;
        outfit.id = o["id"].toString();
        outfit.name = o["name"].toString();
        outfit.skin = o["skin"].toString();
        if (outfit.id.isEmpty() || outfit.name.isEmpty() || outfit.skin.isEmpty() || find(outfit.id))
            continue;
        outfit.slim = o["slim"].toBool();
        outfit.capeId = o["cape"].toString();
        for (const QJsonValue& instance : o["instances"].toArray()) {
            const QString id = instance.toString();
            if (!id.isEmpty() && !outfit.instances.contains(id))
                outfit.instances.append(id);
        }
        // An instance wears one outfit at most; if the file says otherwise the first one wins.
        for (const Outfit& earlier : std::as_const(m_outfits)) {
            for (const QString& id : earlier.instances)
                outfit.instances.removeAll(id);
        }
        m_outfits.append(outfit);
    }

    const QJsonObject origins = root["origins"].toObject();
    for (auto it = origins.begin(); it != origins.end(); ++it) {
        if (!it.value().toString().isEmpty() && !m_origins.contains(it.key()))
            m_origins.insert(it.key(), it.value().toString());
    }
    if (!m_wayBackSaid)
        m_wayBack = { root["wayBack"]["skin"].toString(), root["wayBack"]["before"].toString() };
    return true;
}

QByteArray OutfitStore::serialize() const
{
    QJsonArray outfits;
    for (const Outfit& outfit : m_outfits) {
        QJsonObject o;
        o["id"] = outfit.id;
        o["name"] = outfit.name;
        o["skin"] = outfit.skin;
        o["slim"] = outfit.slim;
        o["cape"] = outfit.capeId;
        o["instances"] = QJsonArray::fromStringList(outfit.instances);
        outfits.append(o);
    }
    QJsonObject origins;
    for (auto it = m_origins.begin(); it != m_origins.end(); ++it)
        origins[it.key()] = it.value();

    QJsonObject root;
    root["version"] = FormatVersion;
    root["outfits"] = outfits;
    root["origins"] = origins;
    if (!m_wayBack.skin.isEmpty())
        root["wayBack"] = QJsonObject{ { "skin", m_wayBack.skin }, { "before", m_wayBack.before } };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool OutfitStore::flush()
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
        emit changed();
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

void OutfitStore::touch(bool notify)
{
    m_dirty = true;
    m_saveTimer.start(400);
    if (notify)
        emit changed();
}

int OutfitStore::indexOf(const QString& id) const
{
    for (int i = 0; i < m_outfits.size(); i++) {
        if (m_outfits.at(i).id == id)
            return i;
    }
    return -1;
}

const Outfit* OutfitStore::find(const QString& id) const
{
    const int at = indexOf(id);
    return at < 0 ? nullptr : &m_outfits.at(at);
}

QString OutfitStore::freshId() const
{
    // outfit-1, outfit-2 and so on: short, readable in the file, and the next one is never one that is in use.
    int highest = 0;
    for (const Outfit& outfit : m_outfits) {
        bool number = false;
        const int n = outfit.id.section(QLatin1Char('-'), 1).toInt(&number);
        if (number && outfit.id.startsWith(QLatin1String("outfit-")))
            highest = qMax(highest, n);
    }
    QString id = QStringLiteral("outfit-%1").arg(highest + 1);
    // Ids of any other shape from a hand-edited file only have to stay different.
    while (indexOf(id) >= 0)
        id += QLatin1Char('x');
    return id;
}

Outfit OutfitStore::add(const QString& name, const QString& skin, bool slim, const QString& capeId)
{
    Outfit outfit;
    outfit.id = freshId();
    outfit.name = name.trimmed();
    outfit.skin = skin;
    outfit.slim = slim;
    outfit.capeId = capeId;
    // Newest first, like the skins.
    m_outfits.prepend(outfit);
    touch();
    return outfit;
}

bool OutfitStore::rename(const QString& id, const QString& name)
{
    const int at = indexOf(id);
    const QString trimmed = name.trimmed();
    if (at < 0 || trimmed.isEmpty())
        return false;
    if (m_outfits[at].name == trimmed)
        return true;
    m_outfits[at].name = trimmed;
    touch();
    return true;
}

bool OutfitStore::remove(const QString& id)
{
    const int at = indexOf(id);
    if (at < 0)
        return false;
    m_outfits.removeAt(at);
    emit removed(id);
    touch();
    return true;
}

bool OutfitStore::dress(const QString& id, const QString& skin, bool slim, const QString& capeId)
{
    const int at = indexOf(id);
    if (at < 0 || skin.isEmpty())
        return false;
    Outfit& outfit = m_outfits[at];
    if (outfit.skin == skin && outfit.slim == slim && outfit.capeId == capeId)
        return true;
    outfit.skin = skin;
    outfit.slim = slim;
    outfit.capeId = capeId;
    touch();
    return true;
}

bool OutfitStore::assign(const QString& id, const QStringList& instances)
{
    const int at = indexOf(id);
    if (at < 0)
        return false;
    QStringList clean;
    for (const QString& instance : instances) {
        if (!instance.isEmpty() && !clean.contains(instance))
            clean.append(instance);
    }
    for (int i = 0; i < m_outfits.size(); i++) {
        if (i == at) {
            m_outfits[i].instances = clean;
        } else {
            for (const QString& instance : clean)
                m_outfits[i].instances.removeAll(instance);
        }
    }
    touch();
    return true;
}

const Outfit* OutfitStore::forInstance(const QString& instanceId) const
{
    if (instanceId.isEmpty())
        return nullptr;
    for (const Outfit& outfit : m_outfits) {
        if (outfit.instances.contains(instanceId))
            return &outfit;
    }
    return nullptr;
}

void OutfitStore::skinRenamed(const QString& from, const QString& to)
{
    if (from == to)
        return;
    bool any = false;
    for (Outfit& outfit : m_outfits) {
        if (outfit.skin == from) {
            outfit.skin = to;
            any = true;
        }
    }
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

QStringList OutfitStore::skinRemoved(const QString& name)
{
    QStringList gone;
    for (int i = m_outfits.size() - 1; i >= 0; i--) {
        if (m_outfits.at(i).skin == name) {
            gone.prepend(m_outfits.at(i).id);
            m_outfits.removeAt(i);
        }
    }
    for (const QString& id : std::as_const(gone))
        emit removed(id);
    const bool hadOrigin = m_origins.remove(name);
    if (!gone.isEmpty() || hadOrigin)
        touch();
    return gone;
}

void OutfitStore::setOrigin(const QString& skin, const QString& origin)
{
    if (m_origins.value(skin) == origin)
        return;
    if (origin.isEmpty())
        m_origins.remove(skin);
    else
        m_origins.insert(skin, origin);
    // Nobody needs telling: whoever sets a note is building the skin list it goes on.
    touch(false);
}

void OutfitStore::wore(const QString& skin, const QString& before)
{
    if (m_wayBack.skin == skin && (before.isEmpty() || m_wayBack.before == before))
        return;
    m_wayBackSaid = true;
    m_wayBack = before.isEmpty() ? WayBack{} : WayBack{ skin, before };
    touch(false);
}

}  // namespace Wardrobe
