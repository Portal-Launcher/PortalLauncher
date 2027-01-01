// SPDX-License-Identifier: GPL-3.0-only
#include "FittingBuild.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QHash>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QtConcurrentMap>

#include <algorithm>

#include "BuildConfig.h"

namespace Discovery {

namespace {

// So many older builds of one mod are looked at, and so many jars in one go.
constexpr int kMostBack = 12;
constexpr int kMostLooks = 30;
// Up to this size the whole jar costs about as much as its parts one by one.
constexpr qint64 kWhole = 3 * 1024 * 1024;
constexpr qint64 kEnd = 256 * 1024;
constexpr int kPatience = 12000;

using Runtime::ModStop;

QString words(const char* text)
{
    return QCoreApplication::translate("Discover", text);
}

// "1.8.8+1.21.1-fabric": what follows the plus is the game it is for, which goes without saying here.
QString shortOf(const QString& number)
{
    const qsizetype plus = number.indexOf(QLatin1Char('+'));
    return plus > 0 ? number.left(plus) : number;
}

QString fileOf(qsizetype part)
{
    return QStringLiteral("new/%1").arg(part);
}

class Fitting {
   public:
    Fitting(const QList<JarPart>& parts, const QList<Runtime::ModFile>& have, const Runtime::LoaderFacts& facts, const QStringList& rewritten, const JarLook& look)
        : m_parts(parts), m_facts(facts), m_rewritten(rewritten), m_look(look)
    {
        for (const Runtime::ModFile& file : have) {
            if (std::ranges::none_of(parts, [&file](const JarPart& part) { return part.replaces == file.fileName; }))
                m_have.append(file);
        }
        m_choices.resize(parts.size());
        m_says.resize(parts.size());
    }

    QList<JarChoice> run()
    {
        QList<JarBuild> first;
        for (const JarPart& part : m_parts)
            first.append(part.builds.constFirst());
        const auto said = QtConcurrent::blockingMapped<QList<Runtime::JarSays>>(first, [this](const JarBuild& build) { return told(m_look(build)); });
        for (qsizetype i = 0; i < m_parts.size(); i++)
            m_says[i] = said.at(i);

        // Each time round one trouble goes, or is given up on.
        QSet<QString> hopeless;
        for (;;) {
            const QList<ModStop> all = troubles(m_says);
            const auto next = std::ranges::find_if(all, [&hopeless](const ModStop& stop) { return !hopeless.contains(nameOf(stop)); });
            if (next == all.end())
                break;
            if (!settle(*next, all.size()))
                hopeless.insert(nameOf(*next));
        }
        const QList<ModStop> left = troubles(m_says);
        for (const ModStop& stop : left)
            warnOf(stop);
        return m_choices;
    }

   private:
    static Runtime::JarSays told(std::optional<Runtime::JarSays> says)
    {
        if (says)
            return *says;
        // Not knowing what is in one keeps the check from saying anything about what may be in it.
        Runtime::JarSays nothing;
        nothing.complete = false;
        return nothing;
    }

    static QString nameOf(const ModStop& stop)
    {
        return QStringLiteral("%1 %2 %3 %4").arg(static_cast<int>(stop.kind)).arg(stop.id, stop.file, stop.byFiles.join(QLatin1Char(' ')));
    }

    static bool involves(const ModStop& stop, qsizetype part)
    {
        return stop.file == fileOf(part) || stop.byFiles.contains(fileOf(part));
    }

    // What would keep the game from starting because of the new ones. A mod that is not there is fetched or named by the
    // install itself, and what was wrong before is not its business.
    QList<ModStop> troubles(const QList<Runtime::JarSays>& says) const
    {
        QList<Runtime::ModFile> files = m_have;
        for (qsizetype i = 0; i < says.size(); i++)
            files.append({ fileOf(i), true, says.at(i) });
        QList<ModStop> out = Runtime::modStops(files, m_facts, {}, m_rewritten);
        out.removeIf([this](const ModStop& stop) {
            if (stop.kind == ModStop::Kind::Missing || stop.kind == ModStop::Kind::SwitchedOff)
                return true;
            for (qsizetype i = 0; i < m_parts.size(); i++) {
                if (involves(stop, i))
                    return false;
            }
            return true;
        });
        return out;
    }

    bool settle(const ModStop& stop, qsizetype before)
    {
        QList<qsizetype> movers;
        for (const bool dependency : { true, false }) {
            for (qsizetype i = 0; i < m_parts.size(); i++) {
                if (m_parts.at(i).dependency == dependency && involves(stop, i))
                    movers.append(i);
            }
        }
        for (const qsizetype part : std::as_const(movers)) {
            const QList<JarBuild>& builds = m_parts.at(part).builds;
            for (int at = m_choices.at(part).at + 1; at < builds.size() && at <= kMostBack && m_looks < kMostLooks; at++) {
                m_looks++;
                const auto says = m_look(builds.at(at));
                // Taking one blindly because it says nothing would only look like an answer.
                if (!says || !says->complete)
                    continue;
                QList<Runtime::JarSays> with = m_says;
                with[part] = *says;
                const QList<ModStop> after = troubles(with);
                if (after.size() >= before || std::ranges::any_of(after, [&](const ModStop& one) { return one.kind == stop.kind && one.id == stop.id && involves(one, part); }))
                    continue;
                m_says = with;
                m_choices[part].at = at;
                if (m_choices.at(part).note.isEmpty())
                    m_choices[part].note = noteFor(stop, part, shortOf(builds.constFirst().number), shortOf(builds.at(at).number));
                else
                    m_choices[part].note.replace(m_said.value(part), shortOf(builds.at(at).number));
                m_said.insert(part, shortOf(builds.at(at).number));
                return true;
            }
        }
        return false;
    }

    // It goes in all the same: what it waits for may be the next thing somebody updates. But it is said.
    void warnOf(const ModStop& stop)
    {
        for (qsizetype i = 0; i < m_parts.size(); i++) {
            if (!involves(stop, i) || !m_choices.at(i).note.isEmpty())
                continue;
            const QString name = QStringLiteral("%1 %2").arg(m_parts.at(i).title, shortOf(m_parts.at(i).builds.at(m_choices.at(i).at).number));
            m_choices[i].stops = true;
            const bool asks = stop.byFiles.contains(fileOf(i));
            m_choices[i].other = asks ? stop.what : stop.by.value(0);
            m_choices[i].wanted = asks ? stop.wanted : QString();
            if (asks && !stop.wanted.isEmpty())
                m_choices[i].note = words(QT_TRANSLATE_NOOP("Discover", "%1 needs %2 %3, so the game will not start yet.")).arg(name, stop.what, stop.wanted);
            else
                m_choices[i].note = words(QT_TRANSLATE_NOOP("Discover", "%1 does not work with the %2 you have, so the game will not start yet.")).arg(name, asks ? stop.what : stop.by.value(0));
            return;
        }
    }

    QString noteFor(const ModStop& stop, qsizetype part, const QString& newest, const QString& chosen) const
    {
        const QString title = m_parts.at(part).title;
        const bool asks = stop.byFiles.contains(fileOf(part));
        if (asks && !stop.wanted.isEmpty())
            return words(QT_TRANSLATE_NOOP("Discover", "%1 needs %2 %3, so %4 %5 was chosen.")).arg(newest, stop.what, stop.wanted, title, chosen);
        // It stands in somebody else's way, or refuses to start beside them.
        const QString other = asks ? stop.what : stop.by.value(0);
        return words(QT_TRANSLATE_NOOP("Discover", "%1 does not work with the %2 you have, so %3 %4 was chosen.")).arg(newest, other, title, chosen);
    }

    const QList<JarPart>& m_parts;
    QList<Runtime::ModFile> m_have;
    const Runtime::LoaderFacts& m_facts;
    const QStringList& m_rewritten;
    const JarLook& m_look;
    QList<JarChoice> m_choices;
    QList<Runtime::JarSays> m_says;
    QHash<qsizetype, QString> m_said;
    int m_looks = 0;
};

}  // namespace

QList<JarChoice> fittingBuilds(const QList<JarPart>& parts, const QList<Runtime::ModFile>& have, const Runtime::LoaderFacts& facts, const QStringList& rewritten, const JarLook& look)
{
    return Fitting(parts, have, facts, rewritten, look).run();
}

JarBuild jarBuildOf(const ParsedVersion& version)
{
    // The size is in the row: the indexed one only has it where a download is to be held to it.
    return { version.indexed.fileId.toString(), version.row.value(QStringLiteral("number")).toString(), version.indexed.downloadUrl, version.row.value(QStringLiteral("size")).toLongLong(),
             version.indexed.hash };
}

std::optional<Runtime::JarSays> lookAtJar(const JarBuild& build, const std::function<bool()>& stopped)
{
    static QMutex s_lock;
    static QHash<QString, Runtime::JarSays> s_known;
    const QString name = build.hash.isEmpty() ? build.url : build.hash;
    {
        const QMutexLocker lock(&s_lock);
        if (const auto known = s_known.constFind(name); known != s_known.constEnd())
            return *known;
    }
    const QUrl url(build.url);
    if (stopped && stopped())
        return {};
    if (url.scheme() != QLatin1String("https") || build.size < 22) {
        qWarning() << "Cannot look into" << build.number << "before it is fetched: address" << build.url << "size" << build.size;
        return {};
    }

    QNetworkAccessManager network;
    const QDeadlineTimer patience(kPatience);
    qint64 from = 0;
    QByteArray held;
    const auto get = [&](qint64 start, qint64 length) -> std::optional<QByteArray> {
        if (patience.hasExpired() || (stopped && stopped()))
            return {};
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, BuildConfig.USER_AGENT);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        const bool part = length < build.size;
        if (part)
            request.setRawHeader("Range", QStringLiteral("bytes=%1-%2").arg(start).arg(start + length - 1).toLatin1());
        QNetworkReply* reply = network.get(request);
        QEventLoop loop;
        QTimer watch;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        // A site that answers with everything although a part was asked for is not waited for.
        QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 got, qint64) {
            if (got > length)
                reply->abort();
        });
        QObject::connect(&watch, &QTimer::timeout, &loop, [&] {
            if (patience.hasExpired() || (stopped && stopped()))
                reply->abort();
        });
        watch.start(100);
        if (!reply->isFinished())
            loop.exec();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        delete reply;
        if (status != (part ? 206 : 200) || bytes.size() != length)
            return {};
        return bytes;
    };

    const qint64 first = build.size <= kWhole ? build.size : kEnd;
    from = build.size - first;
    const auto end = get(from, first);
    if (!end) {
        qWarning() << "Could not look into" << build.url;
        return {};
    }
    held = *end;
    bool whole = true;
    const Runtime::JarSays says = Runtime::readJar(
        [&](qint64 start, qint64 length) -> std::optional<QByteArray> {
            if (start >= from && start + length <= from + held.size())
                return held.mid(start - from, length);
            const auto piece = get(start, length);
            whole = whole && piece.has_value();
            return piece;
        },
        build.size);
    if (!whole)
        return {};
    const QMutexLocker lock(&s_lock);
    s_known.insert(name, says);
    return says;
}

}  // namespace Discovery
