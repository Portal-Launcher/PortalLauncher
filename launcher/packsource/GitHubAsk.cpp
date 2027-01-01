// SPDX-License-Identifier: GPL-3.0-only
#include "GitHubAsk.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "GitHubPacks.h"
#include "discover/DiscoverProjectCache.h"

namespace GitHubPacks {

namespace {

constexpr qint64 MINUTE = 60 * 1000;
constexpr qint64 KEPT_CAP = 16LL * 1024 * 1024;
// A README longer than this is a book, and the page would take seconds to lay it out.
constexpr qsizetype README_CAP = 400 * 1024;

qint64 oldEnough(Ask how)
{
    return how == Ask::Page ? 10 * MINUTE : how == Ask::Seldom ? 6 * 60 * MINUTE : MINUTE;
}

QString base()
{
    const QString local = Discovery::standInBase();
    return local.isEmpty() ? QStringLiteral("https://api.github.com") : local + QStringLiteral("/github");
}

// Files out of a repository don't count against the sixty.
QString rawBase()
{
    const QString local = Discovery::standInBase();
    return local.isEmpty() ? QStringLiteral("https://raw.githubusercontent.com") : local + QStringLiteral("/github-raw");
}

Discovery::ProjectCache keptAnswers()
{
    return Discovery::ProjectCache(FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("discover"), QStringLiteral("github")), KEPT_CAP);
}

// One answer on the disk: when it was last known to be true, its tag, and then the answer itself.
struct Kept {
    qint64 asked = 0;
    QByteArray tag;
    QByteArray body;
};

Kept readKept(const QString& repo, const QString& part)
{
    Kept kept;
    const QByteArray all = keptAnswers().read(repo, part);
    const qsizetype first = all.indexOf('\n');
    const qsizetype second = first < 0 ? -1 : all.indexOf('\n', first + 1);
    if (second < 0)
        return kept;
    kept.asked = all.left(first).toLongLong();
    kept.tag = all.mid(first + 1, second - first - 1);
    kept.body = all.mid(second + 1);
    return kept;
}

void writeKept(const QString& repo, const QString& part, const Kept& kept)
{
    static_cast<void>(QtConcurrent::run([folder = keptAnswers(), repo, part, kept] {
        folder.store(repo, part, QByteArray::number(kept.asked) + '\n' + kept.tag + '\n' + kept.body);
        folder.trim();
    }));
}

struct Waiting {
    QPointer<QObject> owner;
    Done done;
};

// What is being asked right now, each once however many want to know.
QHash<QString, QList<Waiting>>& waiting()
{
    static QHash<QString, QList<Waiting>> all;
    return all;
}

// Until when GitHub wants to be left alone. Kept on the disk too, since starting the launcher again changes nothing there.
qint64& closedUntil()
{
    static qint64 until = readKept(QStringLiteral("github"), QStringLiteral("limit")).asked;
    return until;
}

void closeUntil(qint64 until)
{
    // Never longer than its own hour, whatever the clocks say.
    until = std::min(until, QDateTime::currentMSecsSinceEpoch() + 65 * MINUTE);
    if (until <= closedUntil())
        return;
    closedUntil() = until;
    writeKept(QStringLiteral("github"), QStringLiteral("limit"), { until, {}, {} });
}

int secondsLeft()
{
    const qint64 left = closedUntil() - QDateTime::currentMSecsSinceEpoch();
    return left > 0 ? static_cast<int>(left / 1000) + 1 : 0;
}

void answer(const QString& key, const Discovery::Reply& reply)
{
    const QList<Waiting> all = waiting().take(key);
    for (const Waiting& one : all) {
        if (one.owner)
            one.done(reply);
    }
}

void answerWith(const QString& key, const QByteArray& body)
{
    Discovery::Reply out;
    out.ok = true;
    out.status = 200;
    out.body = body;
    answer(key, out);
}

// `more` gets a fresh answer before it is kept, and hands it on when it has added what it wants to.
void ask(QObject* owner, const QString& repo, const QString& part, const QString& path, Ask how, Done done, std::function<void(QByteArray, std::function<void(QByteArray)>)> more = {})
{
    const QString key = repo + QLatin1Char('|') + part;
    const bool asked = waiting().contains(key);
    waiting()[key].append({ owner, std::move(done) });
    if (asked)
        return;
    const Kept kept = readKept(repo, part);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    Discovery::Reply early;
    const bool recent = !kept.body.isEmpty() && kept.asked <= now && now - kept.asked < oldEnough(how);
    if (recent && !Discovery::pretendOffline()) {
        early.ok = true;
        early.status = 200;
        early.body = kept.body;
    } else if (const int seconds = secondsLeft(); seconds > 0 && !Discovery::pretendOffline()) {
        early.problem = QStringLiteral("rateLimited");
        early.retryAfter = seconds;
    }
    if (early.ok || !early.problem.isEmpty()) {
        QMetaObject::invokeMethod(qApp, [key, early] { answer(key, early); }, Qt::QueuedConnection);
        return;
    }
    // Asked for the launcher, not for whoever wanted it first: a page that closes takes nothing away from the others.
    Discovery::fetchNewer(qApp, QUrl(base() + path), kept.body.isEmpty() ? QByteArray() : kept.tag, [repo, part, key, kept, more = std::move(more)](const Discovery::Reply& reply) {
        if (reply.freeAt > 0)
            closeUntil(reply.freeAt);
        else if (reply.problem == QLatin1String("rateLimited"))
            closeUntil(QDateTime::currentMSecsSinceEpoch() + std::max(reply.retryAfter, 60) * 1000LL);
        if (!reply.ok) {
            Discovery::Reply out = reply;
            if (out.problem == QLatin1String("rateLimited"))
                out.retryAfter = secondsLeft();
            answer(key, out);
            return;
        }
        auto fresh = [repo, part, key, tag = reply.tag](const QByteArray& body) {
            writeKept(repo, part, { QDateTime::currentMSecsSinceEpoch(), tag, body });
            answerWith(key, body);
        };
        if (reply.status == 304) {
            writeKept(repo, part, { QDateTime::currentMSecsSinceEpoch(), kept.tag, kept.body });
            answerWith(key, kept.body);
            return;
        }
        if (more)
            more(reply.body, fresh);
        else
            fresh(reply.body);
    });
}

void withReadme(const QJsonObject& repo, const QStringList& names, std::function<void(QByteArray)> then)
{
    const QString full = repo.value(QLatin1String("full_name")).toString();
    auto finish = [repo, then](const QByteArray& readme) {
        then(QJsonDocument(QJsonObject{ { "repo", repo }, { "readme", QString::fromUtf8(readme.left(README_CAP)) } }).toJson(QJsonDocument::Compact));
    };
    if (names.isEmpty() || !isRepo(full)) {
        finish({});
        return;
    }
    Discovery::fetch(qApp, QUrl(rawBase() + QLatin1Char('/') + full + QStringLiteral("/HEAD/") + names.first()), [repo, names, then, finish](const Discovery::Reply& reply) {
        // Without one the page has the release notes, and that is no reason to show nothing at all.
        if (reply.problem == QLatin1String("notFound"))
            withReadme(repo, names.mid(1), then);
        else
            finish(reply.ok ? reply.body : QByteArray());
    });
}

}  // namespace

void askProject(QObject* owner, const QString& repo, Ask how, Done done)
{
    ask(owner, repo, QStringLiteral("project"), QStringLiteral("/repos/") + repo, how, std::move(done), [](const QByteArray& body, const std::function<void(QByteArray)>& then) {
        withReadme(QJsonDocument::fromJson(body).object(), { QStringLiteral("README.md"), QStringLiteral("readme.md") }, then);
    });
}

void askReleases(QObject* owner, const QString& repo, Ask how, Done done)
{
    ask(owner, repo, QStringLiteral("releases"), QStringLiteral("/repos/%1/releases?per_page=100").arg(repo), how, std::move(done));
}

qint64 freeAgainAt()
{
    return secondsLeft() > 0 ? closedUntil() : 0;
}

QString problemText(const QString& problem)
{
    const auto say = [](const char* text) { return QCoreApplication::translate("GitHubPacks", text); };
    if (problem == QLatin1String("offline"))
        return say(QT_TRANSLATE_NOOP("GitHubPacks", "GitHub could not be reached. Check your connection."));
    if (problem == QLatin1String("rateLimited")) {
        const qint64 at = freeAgainAt();
        if (at <= 0)
            return say(QT_TRANSLATE_NOOP("GitHubPacks", "GitHub is getting too many requests. Try again in a minute."));
        return say(QT_TRANSLATE_NOOP("GitHubPacks", "GitHub only answers 60 questions an hour from one connection. Portal can ask again at %1."))
            .arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(at + 59 * 1000).time(), QLocale::ShortFormat));
    }
    // GitHub says the same for all three, so nobody can be told which it is.
    if (problem == QLatin1String("notFound"))
        return say(QT_TRANSLATE_NOOP("GitHubPacks", "There is no public repository at this address. It may be private, renamed or deleted."));
    return say(QT_TRANSLATE_NOOP("GitHubPacks", "GitHub answered with an error. It usually clears up within minutes."));
}

}  // namespace GitHubPacks
