// SPDX-License-Identifier: GPL-3.0-only
#include "SkinNotes.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>

namespace Wardrobe {

SkinNotes::SkinNotes(const QString& path, QObject* parent) : QObject(parent), m_path(path), m_file(path, tr("It could not be read, so favourite skins are not marked."))
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { flush(); });
    load();
}

SkinNotes::~SkinNotes()
{
    flush();
}

void SkinNotes::load()
{
    const auto data = m_file.read();
    if (data && !takeIn(*data))
        m_file.damaged();
    else if (m_file.state() == KeptFile::State::Unreadable)
        m_saveTimer.start(2000);
}

// Puts what the file says under what is here already.
bool SkinNotes::takeIn(const QByteArray& data)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const QJsonObject skins = doc.object().value(QLatin1String("skins")).toObject();
    for (auto it = skins.begin(); it != skins.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        Note note;
        note.favourite = o.value(QLatin1String("favourite")).toBool();
        note.worn = qint64(o.value(QLatin1String("worn")).toDouble());
        if (!note.isEmpty() && !m_notes.contains(it.key()))
            m_notes.insert(it.key(), note);
    }
    return true;
}

bool SkinNotes::flush()
{
    m_saveTimer.stop();
    const bool wasUnread = m_file.state() == KeptFile::State::Unreadable;
    if (!m_dirty && !wasUnread)
        return true;
    const auto merge = [this](const QByteArray& data) { return takeIn(data); };
    if (!(m_dirty ? m_file.ready(merge) : m_file.tryAgain(merge))) {
        m_saveTimer.start(5000);
        return false;
    }
    if (wasUnread)
        emit changed();
    if (!m_dirty)
        return true;
    QJsonObject skins;
    for (auto it = m_notes.constBegin(); it != m_notes.constEnd(); ++it) {
        QJsonObject o;
        if (it.value().favourite)
            o[QLatin1String("favourite")] = true;
        if (it.value().worn > 0)
            o[QLatin1String("worn")] = double(it.value().worn);
        skins[it.key()] = o;
    }
    QJsonObject root;
    root[QLatin1String("version")] = 1;
    root[QLatin1String("skins")] = skins;

    if (const QString why = m_file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)); !why.isEmpty()) {
        qWarning() << "Could not write" << m_path << ":" << why;
        // Try again in a while; the changes are still in memory.
        m_saveTimer.start(5000);
        return false;
    }
    m_dirty = false;
    return true;
}

void SkinNotes::touch()
{
    m_dirty = true;
    m_saveTimer.start(400);
    emit changed();
}

void SkinNotes::setFavourite(const QString& skin, bool on)
{
    Note note = m_notes.value(skin);
    if (note.favourite == on)
        return;
    note.favourite = on;
    restore(skin, note);
}

void SkinNotes::markWorn(const QString& skin, qint64 when)
{
    Note note = m_notes.value(skin);
    if (skin.isEmpty() || note.worn == when)
        return;
    note.worn = when;
    restore(skin, note);
}

void SkinNotes::restore(const QString& skin, const Note& note)
{
    if (note.isEmpty()) {
        if (m_notes.remove(skin))
            touch();
        return;
    }
    m_notes.insert(skin, note);
    touch();
}

SkinNotes::Note SkinNotes::take(const QString& skin)
{
    if (!m_notes.contains(skin))
        return {};
    const Note note = m_notes.take(skin);
    touch();
    return note;
}

void SkinNotes::skinRenamed(const QString& from, const QString& to)
{
    if (!m_notes.contains(from) || from == to)
        return;
    m_notes.insert(to, m_notes.take(from));
    touch();
}

}  // namespace Wardrobe