// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePins.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace Portal {

Pins::Pins(const QString& instanceRoot)
    : m_file(fileIn(instanceRoot), QObject::tr("It could not be read, so mods that were kept at a version are not anymore."))
{}

QString Pins::fileIn(const QString& instanceRoot)
{
    return QDir(instanceRoot).filePath(QStringLiteral("portal-pins.json"));
}

QString Pins::keyFor(const QString& provider, const QString& projectId)
{
    if (provider.isEmpty() || projectId.isEmpty())
        return {};
    return provider + QLatin1Char(':') + projectId;
}

void Pins::load()
{
    m_pins.clear();
    if (const auto data = m_file.read(); data && !takeIn(*data))
        m_file.damaged();
}

// Under what is here already.
bool Pins::takeIn(const QByteArray& data)
{
    if (!QJsonDocument::fromJson(data).isObject())
        return false;
    const auto pins = parse(data);
    for (auto it = pins.begin(); it != pins.end(); ++it) {
        if (!m_pins.contains(it.key()))
            m_pins.insert(it.key(), it.value());
    }
    return true;
}

bool Pins::save()
{
    if (m_file.path().isEmpty() || !m_file.ready([this](const QByteArray& data) { return takeIn(data); }))
        return false;
    // No pins, no file.
    return (m_pins.isEmpty() ? m_file.remove() : m_file.write(write(m_pins))).isEmpty();
}

void Pins::pin(const QString& key, const QString& version)
{
    if (!key.isEmpty())
        m_pins.insert(key, version);
}

bool Pins::unpin(const QString& key)
{
    return m_pins.remove(key);
}

QHash<QString, QString> Pins::parse(const QByteArray& json)
{
    QHash<QString, QString> out;
    const QJsonObject pins = QJsonDocument::fromJson(json).object().value(QLatin1String("pins")).toObject();
    for (auto it = pins.begin(); it != pins.end(); ++it) {
        if (!it.key().isEmpty() && it.value().isString())
            out.insert(it.key(), it.value().toString());
    }
    return out;
}

QByteArray Pins::write(const QHash<QString, QString>& pins)
{
    QJsonObject list;
    for (auto it = pins.begin(); it != pins.end(); ++it)
        list.insert(it.key(), it.value());
    return QJsonDocument(QJsonObject{ { QStringLiteral("formatVersion"), 1 }, { QStringLiteral("pins"), list } }).toJson(QJsonDocument::Indented);
}

QStringList Pins::withoutPinned(const QStringList& keys, const Pins& pins)
{
    QStringList out;
    for (const QString& key : keys) {
        if (!pins.isPinned(key))
            out.append(key);
    }
    return out;
}

}  // namespace Portal
