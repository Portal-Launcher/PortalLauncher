// SPDX-License-Identifier: GPL-3.0-only
#include "OutfitStore.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace Wardrobe {

OutfitStore::OutfitStore(const QString& path, QObject* parent) : QObject(parent), m_path(path)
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
    QFile file(m_path);
    if (!file.exists())
        return;

    QByteArray data;
    const bool readable = file.open(QIODevice::ReadOnly);
    if (readable)
        data = file.readAll();
    file.close();

    if (readable && parse(data))
        return;

    m_outfits.clear();
    m_origins.clear();
    // The next save would write over it, so the old file is moved out of the way first.
    QString target = m_path + QStringLiteral(".bad");
    for (int attempt = 0; QFile::exists(target); attempt++) {
        target = m_path + QLatin1Char('.') + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) +
                 (attempt > 0 ? QLatin1Char('-') + QString::number(attempt) : QString()) + QStringLiteral(".bad");
    }
    if (QFile::rename(m_path, target) || QFile::copy(m_path, target))
        m_setAside = target;
    qWarning() << "The wardrobe file" << m_path << "could not be read; starting empty."
               << (m_setAside.isEmpty() ? "The old file could not be kept." : "The old file is kept as " + m_setAside);
}

// False when the data is not a JSON object at all. A file with odd entries is
// read as far as it makes sense: an outfit that lacks a name or a skin is skipped.
bool OutfitStore::parse(const QByteArray& data)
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
        if (!it.value().toString().isEmpty())
            m_origins.insert(it.key(), it.value().toString());
    }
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
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool OutfitStore::flush()
{
    if (!m_dirty)
        return true;
    m_saveTimer.stop();
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return false;
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(serialize()) < 0 || !file.commit()) {
        qWarning() << "Could not write the wardrobe file" << m_path << ":" << file.errorString();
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
    m_saveTimer.start();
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

}  // namespace Wardrobe
