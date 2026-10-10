// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePins.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace Portal {

Pins::Pins(const QString& instanceRoot) : m_file(fileIn(instanceRoot)) {}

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
    QFile file(m_file);
    if (file.open(QIODevice::ReadOnly))
        m_pins = parse(file.readAll());
}

bool Pins::save() const
{
    if (m_file.isEmpty())
        return false;
    if (m_pins.isEmpty()) {
        // No pins, no file.
        return !QFile::exists(m_file) || QFile::remove(m_file);
    }
    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(write(m_pins));
    return file.commit();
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
