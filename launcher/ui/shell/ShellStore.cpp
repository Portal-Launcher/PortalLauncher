// SPDX-License-Identifier: GPL-3.0-only
#include "ShellStore.h"

#include <QDebug>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QtConcurrentRun>

#include <algorithm>
#include <optional>
#include <utility>

#include "SetAside.h"

namespace Portal {

Store::Store(const QString& path, QObject* parent) : QObject(parent), m_path(path), m_file(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { saveInBackground(); });
    load();
}

Store::~Store()
{
    flush();
}

void Store::load()
{
    const auto data = m_file.read();
    if (data && !takeIn(*data))
        damaged();
    else if (m_file.state() == KeptFile::State::Unreadable)
        retryLater();
}

void Store::damaged()
{
    m_file.damaged();
    m_setAside = m_file.keptAs();
    qWarning() << "The library settings" << m_path << "are not valid; starting fresh."
               << (m_setAside.isEmpty() ? "The old file could not be kept." : "The old file is kept as " + m_setAside);
    m_notices.append({ QStringLiteral("warning"), tr("Pins and covers could not be loaded"),
                       m_setAside.isEmpty() ? tr("The settings file was damaged, so Portal started with a clean one.")
                                            : tr("The settings file was damaged, so Portal started with a clean one. The old one is kept next to it as %1.")
                                                  .arg(QFileInfo(m_setAside).fileName()) });
    emit noticesChanged();
}

// Whether the file has been seen. When it only can be read now, what it says comes in under what was changed meanwhile.
bool Store::caughtUp()
{
    if (m_file.state() == KeptFile::State::Read || m_file.state() == KeptFile::State::Missing)
        return true;
    std::optional<QByteArray> found;
    const auto look = [&found](const QByteArray& data) {
        found = data;
        return true;
    };
    if (!(m_dirty ? m_file.ready(look) : m_file.tryAgain(look)))
        return false;
    if (found && !takeIn(*found))
        damaged();
    emit readAgain();
    return true;
}

// False when the data is not a JSON object at all. A file with odd fields is
// read as far as it makes sense.
bool Store::takeIn(const QByteArray& data)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();

    const int version = root["version"].toInt(0);
    if (version > FormatVersion) {
        // Written by a newer launcher. What is understood is used, but the next
        // save would drop what is not, so the file is copied aside first.
        SetAside::keep(m_path, {}, &m_setAside);
        qWarning() << "The library settings were saved by a newer version of the launcher (format" << version << ", this one knows"
                   << FormatVersion << "). Kept a copy as" << m_setAside;
        m_notices.append({ QStringLiteral("warning"), tr("These settings come from a newer Portal"),
                           tr("Some of it may not show up here. A copy is kept next to the file.") });
    }

    for (const auto& id : root["pinned"].toArray())
        m_pinned.insert(id.toString());

    const QJsonObject covers = root["covers"].toObject();
    for (auto it = covers.begin(); it != covers.end(); ++it)
        if (!m_covers.contains(it.key()))
            m_covers.insert(it.key(), it.value().toString());

    const QJsonObject groups = root["groups"].toObject();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        if (m_groups.contains(it.key()))
            continue;
        const QJsonObject g = it.value().toObject();
        m_groups.insert(it.key(), { g["icon"].toString(), g["color"].toString() });
    }

    const QJsonObject details = root["details"].toObject();
    for (auto it = details.begin(); it != details.end(); ++it) {
        if (m_details.contains(it.key()))
            continue;
        const QJsonObject d = it.value().toObject();
        Details out;
        out.mcVersion = d["mc"].toString();
        out.loader = d["loader"].toString();
        out.loaderVersion = d["loaderVersion"].toString();
        out.modCount = d["mods"].toInt();
        out.stamp = static_cast<qint64>(d["stamp"].toDouble());
        out.screenshot = d["shot"].toString();
        out.shotColor = d["shotColor"].toString();
        out.shotJudged = d["shotJudged"].toBool();
        out.unreadable = d["bad"].toBool();
        m_details.insert(it.key(), out);
    }

    const QJsonObject misc = root["misc"].toObject();
    for (auto it = misc.begin(); it != misc.end(); ++it) {
        if (!m_misc.contains(it.key()))
            m_misc.insert(it.key(), it.value());
    }
    return true;
}

QList<Store::Notice> Store::takeNotices()
{
    return std::exchange(m_notices, {});
}

QByteArray Store::serialize() const
{
    QJsonObject root;
    root["version"] = FormatVersion;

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
        QJsonObject d{ { "mc", it->mcVersion },
                       { "loader", it->loader },
                       { "loaderVersion", it->loaderVersion },
                       { "mods", it->modCount },
                       { "stamp", static_cast<double>(it->stamp) },
                       { "shot", it->screenshot },
                       { "shotColor", it->shotColor } };
        if (it->shotJudged)
            d["shotJudged"] = true;
        if (it->unreadable)
            d["bad"] = true;
        details.insert(it.key(), d);
    }
    root["details"] = details;
    root["misc"] = m_misc;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool Store::flush()
{
    // A write still going on a worker would land after this one and undo it.
    if (m_writing.isRunning())
        m_writing.waitForFinished();
    if (!m_dirty)
        return true;
    m_saveTimer.stop();
    if (!caughtUp()) {
        saved(tr("The file that is there cannot be read."));
        return false;
    }
    const QString why = m_file.write(serialize());
    if (why.isEmpty())
        m_dirty = false;
    saved(why);
    return why.isEmpty();
}

void Store::saveInBackground()
{
    if (!caughtUp()) {
        if (m_dirty)
            saved(tr("The file that is there cannot be read."));
        else
            retryLater();
        return;
    }
    if (!m_dirty)
        return;
    if (m_writing.isRunning()) {
        m_writeAgain = true;
        return;
    }
    const QByteArray data = serialize();
    m_dirty = false;
    m_writing = QtConcurrent::run([path = m_path, data] { return KeptFile::save(path, data); });
    m_writing.then(this, [this](const QString& why) {
        if (!why.isEmpty())
            m_dirty = true;
        else
            m_file.written();
        saved(why);
        if (std::exchange(m_writeAgain, false) && m_dirty && m_failures == 0)
            saveInBackground();
    });
}

void Store::saved(const QString& why)
{
    if (!why.isEmpty()) {
        m_failures++;
        qWarning() << "Could not save the library settings to" << m_path << ":" << why << "(attempt" << m_failures << ", trying again later)";
        if (m_failures == 1) {
            m_notices.append({ QStringLiteral("error"), tr("Pins and covers could not be saved"),
                               tr("Portal will keep trying. Check that the data folder can be written to.") });
            emit noticesChanged();
        }
        retryLater();
        return;
    }
    if (m_failures > 0)
        qInfo() << "Saved the library settings after" << m_failures << "failed attempt(s).";
    m_failures = 0;
}
// Two seconds, then longer, never more than a minute.
void Store::retryLater()
{
    m_saveTimer.start(std::min(60000, 2000 << std::clamp(m_failures - 1, 0, 5)));
}

void Store::touch()
{
    m_dirty = true;
    // While saving keeps failing the retry timer is left alone, so typing does not postpone it forever.
    if (m_failures == 0)
        m_saveTimer.start(400);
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

Store::Entry Store::entry(const QString& id) const
{
    Entry out;
    out.pinned = m_pinned.contains(id);
    out.cover = m_covers.value(id);
    out.hasDetails = m_details.contains(id);
    out.details = m_details.value(id);
    return out;
}

void Store::restore(const QString& id, const Entry& entry)
{
    setPinned(id, entry.pinned);
    setCover(id, entry.cover);
    if (entry.hasDetails)
        setDetails(id, entry.details);
}

}  // namespace Portal
