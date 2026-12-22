// SPDX-License-Identifier: GPL-3.0-only
#include "SkinDrafts.h"

#include <QBuffer>
#include <QDateTime>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrentRun>

#include <algorithm>

#include "ui/shell/skin/SkinImage.h"

namespace Wardrobe {

namespace {
constexpr int DelayMs = 1500;
constexpr int RetryMs = 5000;
}  // namespace

SkinDrafts::SkinDrafts(const QString& path, QObject* parent)
    : QObject(parent), m_file(path, tr("It could not be read, so changes to a skin that were not saved are gone."))
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] { write(); });
    connect(&m_writer, &QFutureWatcher<QString>::finished, this, [this] {
        // flush() may have waited for this one already.
        if (m_writing)
            written(m_writer.result());
    });
    const auto data = m_file.read();
    if (data && !takeIn(*data))
        m_file.damaged();
    else if (m_file.state() == KeptFile::State::Unreadable)
        m_timer.start(RetryMs);
}

SkinDrafts::~SkinDrafts()
{
    flush();
}

QStringList SkinDrafts::skins() const
{
    QStringList names = m_drafts.keys();
    std::sort(names.begin(), names.end(), [this](const QString& a, const QString& b) { return m_drafts.value(a).at > m_drafts.value(b).at; });
    return names;
}

// Puts what the file says under what is here already.
bool SkinDrafts::takeIn(const QByteArray& data)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject())
        return false;
    const QJsonArray edits = doc.object().value(QLatin1String("edits")).toArray();
    for (const QJsonValue& value : edits) {
        const QJsonObject o = value.toObject();
        const QString skin = o.value(QLatin1String("skin")).toString();
        Draft draft;
        draft.picture = SkinKit::decode(QByteArray::fromBase64(o.value(QLatin1String("png")).toString().toLatin1()));
        draft.slim = o.value(QLatin1String("slim")).toBool();
        draft.at = qint64(o.value(QLatin1String("at")).toDouble());
        if (!skin.isEmpty() && !draft.isEmpty() && !m_drafts.contains(skin))
            m_drafts.insert(skin, draft);
    }
    return true;
}

QByteArray SkinDrafts::serialize(const Drafts& drafts)
{
    QJsonArray edits;
    for (auto it = drafts.constBegin(); it != drafts.constEnd(); ++it) {
        QBuffer png;
        png.open(QIODevice::WriteOnly);
        it.value().picture.save(&png, "PNG");
        QJsonObject o;
        o[QLatin1String("skin")] = it.key();
        o[QLatin1String("slim")] = it.value().slim;
        o[QLatin1String("at")] = double(it.value().at);
        o[QLatin1String("png")] = QString::fromLatin1(png.data().toBase64());
        edits.append(o);
    }
    QJsonObject root;
    root[QLatin1String("version")] = 1;
    root[QLatin1String("edits")] = edits;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

void SkinDrafts::touch()
{
    m_dirty = true;
    // Not put off by the next stroke, or a long drawing would never be written.
    if (!m_timer.isActive())
        m_timer.start(DelayMs);
}

void SkinDrafts::keep(const QString& skin, const QImage& picture, bool slim)
{
    if (skin.isEmpty() || picture.isNull())
        return;
    m_drafts.insert(skin, { picture, slim, QDateTime::currentMSecsSinceEpoch() });
    touch();
}

SkinDrafts::Draft SkinDrafts::take(const QString& skin)
{
    if (!m_drafts.contains(skin))
        return {};
    const Draft draft = m_drafts.take(skin);
    touch();
    return draft;
}

void SkinDrafts::restore(const QString& skin, const Draft& draft)
{
    if (draft.isEmpty())
        return;
    m_drafts.insert(skin, draft);
    touch();
}

void SkinDrafts::skinRenamed(const QString& from, const QString& to)
{
    if (from != to)
        restore(to, take(from));
}

bool SkinDrafts::ready()
{
    const auto merge = [this](const QByteArray& data) { return takeIn(data); };
    if (m_dirty ? m_file.ready(merge) : m_file.tryAgain(merge))
        return true;
    m_timer.start(RetryMs);
    return false;
}

void SkinDrafts::write()
{
    // The one that is running starts the next one when it is done.
    if (m_writing || !ready() || !m_dirty)
        return;
    if (m_drafts.isEmpty()) {
        flush();
        return;
    }
    m_dirty = false;
    m_writing = true;
    m_writer.setFuture(QtConcurrent::run([path = m_file.path(), drafts = m_drafts] { return KeptFile::save(path, serialize(drafts)); }));
}

void SkinDrafts::written(const QString& why)
{
    m_writing = false;
    if (why.isEmpty()) {
        m_file.written();
    } else {
        qWarning() << "Could not write" << m_file.path() << ":" << why;
        m_dirty = true;
    }
    if (m_dirty && !m_timer.isActive())
        m_timer.start(why.isEmpty() ? DelayMs : RetryMs);
}

bool SkinDrafts::flush()
{
    if (m_writing) {
        m_writer.waitForFinished();
        written(m_writer.result());
    }
    m_timer.stop();
    if (!m_dirty)
        return true;
    if (!ready())
        return false;
    const QString why = m_drafts.isEmpty() ? m_file.remove() : m_file.write(serialize(m_drafts));
    m_dirty = !why.isEmpty();
    if (m_dirty) {
        qWarning() << "Could not write" << m_file.path() << ":" << why;
        m_timer.start(RetryMs);
    }
    return !m_dirty;
}

}  // namespace Wardrobe
