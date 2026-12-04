// SPDX-License-Identifier: GPL-3.0-only
#include "ShellStore.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace Portal {

Store::Store(const QString& path, QObject* parent) : QObject(parent), m_path(path)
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
    QFile file(m_path);
    if (!file.exists())
        return;

    QByteArray data;
    const bool readable = file.open(QIODevice::ReadOnly);
    if (readable)
        data = file.readAll();
    file.close();

    if (!readable || !parse(data)) {
        const QString why = readable ? QStringLiteral("it is not valid JSON") : file.errorString();
        // Starting fresh would overwrite it on the next save, so it is moved out of the way first.
        m_setAside = moveAside(false);
        qWarning() << "The library settings" << m_path << "could not be read (" << why << "); starting fresh."
                   << (m_setAside.isEmpty() ? "The old file could not be kept." : "The old file is kept as " + m_setAside);
        m_pinned.clear();
        m_covers.clear();
        m_groups.clear();
        m_details.clear();
        m_misc = QJsonObject();
        m_notices.append({ QStringLiteral("warning"), tr("Pins and covers could not be loaded"),
                           m_setAside.isEmpty() ? tr("The settings file was damaged, so Portal started with a clean one.")
                                                : tr("The settings file was damaged, so Portal started with a clean one. The old one is kept next to it as %1.")
                                                      .arg(QFileInfo(m_setAside).fileName()) });
    }
}

// False when the data is not a JSON object at all. A file with odd fields is
// read as far as it makes sense.
bool Store::parse(const QByteArray& data)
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
        m_setAside = moveAside(true);
        qWarning() << "The library settings were saved by a newer version of the launcher (format" << version << ", this one knows"
                   << FormatVersion << "). Kept a copy as" << m_setAside;
        m_notices.append({ QStringLiteral("warning"), tr("These settings come from a newer Portal"),
                           tr("Some of it may not show up here. A copy is kept next to the file.") });
    }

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
        out.shotJudged = d["shotJudged"].toBool();
        out.unreadable = d["bad"].toBool();
        m_details.insert(it.key(), out);
    }

    m_misc = root["misc"].toObject();
    return true;
}

// Renames (or copies) the file to <path>.bad, or to a dated name when that is taken.
QString Store::moveAside(bool copyOnly)
{
    QString target = m_path + QStringLiteral(".bad");
    for (int attempt = 0; QFile::exists(target); attempt++) {
        target = m_path + QLatin1Char('.') + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) +
                 (attempt > 0 ? QLatin1Char('-') + QString::number(attempt) : QString()) + QStringLiteral(".bad");
    }
    if (!copyOnly && QFile::rename(m_path, target))
        return target;
    if (QFile::copy(m_path, target)) {
        // A copy is the next best thing; the original is replaced by the next save anyway.
        return target;
    }
    return {};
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

// Empty when it worked, else why not.
static QString writeStore(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return file.errorString();
    file.write(data);
    if (!file.commit())
        return file.errorString();
    return {};
}

bool Store::flush()
{
    // A write still going on a worker would land after this one and undo it.
    if (m_writing.isRunning())
        m_writing.waitForFinished();
    if (!m_dirty)
        return true;
    m_saveTimer.stop();
    const QString why = writeStore(m_path, serialize());
    if (why.isEmpty())
        m_dirty = false;
    saved(why);
    return why.isEmpty();
}

void Store::saveInBackground()
{
    if (!m_dirty)
        return;
    if (m_writing.isRunning()) {
        m_writeAgain = true;
        return;
    }
    const QByteArray data = serialize();
    m_dirty = false;
    m_writing = QtConcurrent::run([path = m_path, data] { return writeStore(path, data); });
    m_writing.then(this, [this](const QString& why) {
        if (!why.isEmpty())
            m_dirty = true;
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
    m_saveTimer.start(std::min(60000, 2000 << std::min(m_failures - 1, 5)));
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
