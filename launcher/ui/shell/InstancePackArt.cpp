// SPDX-License-Identifier: GPL-3.0-only
#include "InstancePackArt.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrlQuery>
#include <QtConcurrentRun>

#include "Application.h"
#include "DiscoverImageProvider.h"
#include "ForeignPicture.h"
#include "InstancePoster.h"
#include "ShellStore.h"
#include "discover/DiscoverFetch.h"
#include "discover/DiscoverParse.h"

namespace Portal {

namespace {

const QString kModrinth = QStringLiteral("modrinth");
const QString kFlame = QStringLiteral("flame");
// One request carries this many packs at most.
const int kPerRequest = 40;
const int kPicturesAtOnce = 2;
// How many of a pack's pictures are looked at before a small one has to do.
const int kTries = 3;
// After the first pack is asked about. The library is on screen long before.
const int kStartDelayMs = 2500;
// The widest a kept picture is. Home's banner is the largest place one goes; what makers upload can be
// several times that and would be read in full for every card.
const int kWidest = 1920;
// Marks the address of a picture that is kept at that size, so Discover's own copy of it stays whole.
const QString kCoverMark = QStringLiteral("#cover");

QString text(const QJsonObject& object, const char* key)
{
    return object.value(QLatin1String(key)).toString();
}

}  // namespace

QString PackArt::keyFor(const QString& type, const QString& project)
{
    return QStringLiteral("packArtwork:") + type + QLatin1Char(':') + project;
}

PackArt::Answer PackArt::fromJson(const QJsonValue& value)
{
    Answer out;
    // Older builds kept only the picture's address, wrapped for the image provider.
    if (value.isString()) {
        QString address = value.toString();
        const QString wrapper = QStringLiteral("image://discover/");
        if (address.startsWith(wrapper))
            address = Discovery::remoteImageUrl(address.mid(wrapper.size()));
        out.picture = address;
        out.iconKnown = false;
        out.whole = false;
        return out;
    }
    const QJsonObject object = value.toObject();
    out.picture = text(object, "url");
    out.logo = object.value(QLatin1String("logo")).toBool();
    out.icon = text(object, "icon");
    out.lead = text(object, "lead");
    out.iconKnown = object.contains(QLatin1String("icon"));
    out.whole = object.value(QLatin1String("whole")).toBool();
    out.size = QSize(object.value(QLatin1String("w")).toInt(), object.value(QLatin1String("h")).toInt());
    if (out.size.isEmpty())
        out.size = QSize();
    out.swatches = Poster::decode(text(object, "sw"));
    out.title = text(object, "title");
    out.author = text(object, "author");
    out.summary = text(object, "summary");
    out.page = text(object, "page");
    out.at = static_cast<qint64>(object.value(QLatin1String("at")).toDouble());
    return out;
}

QJsonValue PackArt::toJson(const Answer& answer)
{
    QJsonObject object;
    object.insert(QLatin1String("at"), static_cast<double>(answer.at));
    auto put = [&object](const char* key, const QString& value) {
        if (!value.isEmpty())
            object.insert(QLatin1String(key), value);
    };
    put("url", answer.picture);
    put("lead", answer.lead);
    put("title", answer.title);
    put("author", answer.author);
    put("summary", answer.summary);
    put("page", answer.page);
    put("sw", Poster::encode(answer.swatches));
    // Written down when it is empty as well: that there is no logo is known then.
    if (answer.iconKnown)
        object.insert(QLatin1String("icon"), answer.icon);
    if (answer.whole)
        object.insert(QLatin1String("whole"), true);
    if (answer.logo)
        object.insert(QLatin1String("logo"), true);
    if (answer.size.isValid()) {
        object.insert(QLatin1String("w"), answer.size.width());
        object.insert(QLatin1String("h"), answer.size.height());
    }
    return object;
}

bool PackArt::due(const Answer& answer, qint64 now)
{
    // A clock that went backwards must not keep an answer alive for ever.
    return answer.at <= 0 || !answer.iconKnown || !answer.whole || now - answer.at >= kFreshMs || answer.at > now + kFreshMs;
}

QStringList PackArt::pictures(const QJsonObject& project, bool modrinth)
{
    // The one the maker put forward, then those that show the game, then those that show its menus.
    static const QRegularExpression menus(QStringLiteral("\\b(menus?|settings?|options?|config(uration)?|gui|hud|title screen|loading screen|mod ?list|changelog|roadmap)\\b"),
                                          QRegularExpression::CaseInsensitiveOption);
    QStringList ranked[3];
    for (const QJsonValue& value : project.value(modrinth ? QLatin1String("gallery") : QLatin1String("screenshots")).toArray()) {
        const QJsonObject one = value.toObject();
        // Modrinth's "url" is a copy 350 pixels wide, which no card can be filled with; "raw_url" is the picture itself.
        QString url = modrinth ? text(one, "raw_url") : QString();
        if (url.isEmpty())
            url = text(one, "url");
        if (url.isEmpty())
            continue;
        ranked[one.value(QLatin1String("featured")).toBool() ? 0 : text(one, "title").contains(menus) ? 2 : 1].append(url + kCoverMark);
    }
    return ranked[0] + ranked[1] + ranked[2];
}

PackArt::Answer PackArt::pick(const QJsonObject& project, bool modrinth)
{
    Answer out;
    out.picture = pictures(project, modrinth).value(0);
    if (modrinth) {
        out.title = text(project, "title");
        out.summary = text(project, "description");
        const QString slug = text(project, "slug");
        if (!slug.isEmpty())
            out.page = QStringLiteral("https://modrinth.com/modpack/") + slug;
        // "icon_url" is 96 pixels wide. The one it was made from stands beside it, and Discord shows it larger than that.
        out.icon = text(project, "raw_icon_url");
        if (out.icon.isEmpty())
            out.icon = text(project, "icon_url");
        if (out.picture.isEmpty()) {
            out.picture = text(project, "icon_url");
            out.logo = !out.picture.isEmpty();
        }
        return out;
    }
    out.title = text(project, "name");
    out.summary = text(project, "summary");
    out.page = text(project.value(QLatin1String("links")).toObject(), "websiteUrl");
    QStringList names;
    for (const QJsonValue& value : project.value(QLatin1String("authors")).toArray()) {
        const QString name = text(value.toObject(), "name");
        if (!name.isEmpty())
            names.append(name);
    }
    out.author = names.join(QLatin1String(", "));
    out.icon = text(project.value(QLatin1String("logo")).toObject(), "url");
    if (out.picture.isEmpty()) {
        out.picture = out.icon;
        out.logo = !out.picture.isEmpty();
    }
    return out;
}

PackArt::PackArt(Store* store, QObject* parent) : QObject(parent), m_store(store)
{
    m_start.setSingleShot(true);
    m_start.setInterval(kStartDelayMs);
    connect(&m_start, &QTimer::timeout, this, &PackArt::begin);
}

PackArt::Answer PackArt::answer(const QString& type, const QString& project) const
{
    return fromJson(m_store->value(keyFor(type, project)));
}

void PackArt::want(const QString& type, const QString& project)
{
    if (project.isEmpty() || (type != kModrinth && type != kFlame))
        return;
    const QString key = keyFor(type, project);
    if (m_asked.contains(key))
        return;
    const Answer known = answer(type, project);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!due(known, now)) {
        // The site answered, but the picture never made it here.
        if (!known.picture.isEmpty() && !known.size.isValid() && now - known.at >= kRetryMs) {
            m_asked.insert(key);
            m_pictures.append({ type, project, known });
            if (!m_start.isActive() && !m_asking)
                m_start.start();
        }
        return;
    }
    m_asked.insert(key);
    m_waiting[type].append(project);
    if (!m_start.isActive() && !m_asking)
        m_start.start();
}

void PackArt::begin()
{
    if (m_asking)
        return;
    for (const QString& type : { kModrinth, kFlame }) {
        QStringList& waiting = m_waiting[type];
        if (waiting.isEmpty())
            continue;
        const QStringList batch = waiting.mid(0, kPerRequest);
        waiting = waiting.mid(batch.size());
        ask(type, batch);
        return;
    }
    nextPicture();
}

void PackArt::ask(const QString& type, const QStringList& projects)
{
    m_asking = true;
    m_requests++;
    const bool modrinth = type == kModrinth;
    auto done = [this, type, projects, modrinth](const Discovery::Reply& reply) {
        m_asking = false;
        // No connection, or the site is busy: nothing is written down, and the packs are asked about the next time the launcher starts.
        if (reply.ok) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply.body);
            const QJsonArray list = modrinth ? doc.array() : doc.object().value(QLatin1String("data")).toArray();
            QSet<QString> seen;
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            for (const QJsonValue& value : list) {
                const QJsonObject project = value.toObject();
                const QString id = modrinth ? text(project, "id") : QString::number(project.value(QLatin1String("id")).toInt());
                // Modrinth accepts a slug where an id goes and answers with the id.
                QString asked = projects.contains(id) ? id : QString();
                if (asked.isEmpty() && modrinth && projects.contains(text(project, "slug")))
                    asked = text(project, "slug");
                if (asked.isEmpty())
                    continue;
                seen.insert(asked);
                Answer found = pick(project, modrinth);
                found.at = now;
                // What was picked last time has already been measured. It stands until the page puts another one first.
                const Answer before = answer(type, asked);
                const QStringList others = pictures(project, modrinth);
                if (before.size.isValid() && (before.lead.isEmpty() ? before.picture : before.lead) == found.picture) {
                    found.picture = before.picture;
                    found.lead = before.lead;
                    found.size = before.size;
                    found.swatches = before.swatches;
                }
                settle(type, asked, found);
                if (!found.picture.isEmpty() && !found.size.isValid())
                    m_pictures.append({ type, asked, found, others.mid(1, kTries - 1) });
            }
            // A pack the site no longer lists has no picture, and that is an answer too.
            for (const QString& project : projects) {
                if (seen.contains(project))
                    continue;
                Answer none;
                none.at = now;
                settle(type, project, none);
            }
        }
        begin();
    };
    if (modrinth) {
        QUrl url(Discovery::modrinthBase() + QStringLiteral("/projects"));
        QJsonArray ids;
        for (const QString& project : projects)
            ids.append(project);
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("ids"), QString::fromUtf8(QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact)))));
        url.setQuery(query);
        Discovery::fetchKept(this, url, done);
        return;
    }
    QJsonArray ids;
    for (const QString& project : projects)
        ids.append(project.toInt());
    const QByteArray body = QJsonDocument(QJsonObject{ { QStringLiteral("modIds"), ids } }).toJson(QJsonDocument::Compact);
    Discovery::fetchPost(this, QUrl(Discovery::curseforgeBase() + QStringLiteral("/mods")), body, done);
}

void PackArt::settle(const QString& type, const QString& project, const Answer& found)
{
    if (answer(type, project) == found)
        return;
    m_store->setValue(keyFor(type, project), toJson(found));
    emit answered(type, project);
}

void PackArt::nextPicture()
{
    while (m_fetching < kPicturesAtOnce && !m_pictures.isEmpty()) {
        const Picture job = m_pictures.takeFirst();
        const QString file = DiscoverImageProvider::fileFor(job.answer.picture);
        m_fetching++;
        if (QFileInfo::exists(file)) {
            measure(job, file);
            continue;
        }
        if (Discovery::pretendOffline()) {
            finishPicture(job);
            continue;
        }
        m_requests++;
        QNetworkRequest request{ QUrl(job.answer.picture) };
        request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent().toUtf8());
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(20000);
        QNetworkReply* reply = APPLICATION->network()->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, job, file] {
            const QByteArray body = reply->readAll();
            const bool ok = reply->error() == QNetworkReply::NoError && !body.isEmpty();
            reply->deleteLater();
            if (ok) {
                QDir().mkpath(QFileInfo(file).absolutePath());
                QFile part(file + QStringLiteral(".part"));
                if (part.open(QIODevice::WriteOnly) && part.write(body) == body.size()) {
                    part.close();
                    QFile::remove(file);
                    if (part.rename(file)) {
                        measure(job, file);
                        return;
                    }
                }
            }
            finishPicture(job);
        });
    }
}

// How large the picture is and what colours it is made of, read off the GUI thread.
void PackArt::measure(const Picture& job, const QString& file)
{
    QPointer<PackArt> self(this);
    (void)QtConcurrent::run([self, job, file] {
        Picture done = job;
        QImageReader reader(file);
        reader.setAutoTransform(true);
        const QSize full = ForeignPicture::accepts(reader) ? reader.size() : QSize();
        if (full.isValid()) {
            QSize shown = full;
            QImage small;
            if (full.width() > kWidest && job.answer.picture.endsWith(kCoverMark)) {
                reader.setScaledSize(QSize(kWidest, qMax(1, qRound(double(full.height()) * kWidest / full.width()))));
                const QImage kept = reader.read();
                if (!kept.isNull()) {
                    QSaveFile out(file);
                    if (out.open(QIODevice::WriteOnly) && kept.convertToFormat(QImage::Format_RGB32).save(&out, "JPG", 90) && out.commit())
                        shown = kept.size();
                }
                small = kept.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            } else {
                reader.setScaledSize(full.scaled(64, 64, Qt::KeepAspectRatio));
                small = reader.read();
            }
            if (!small.isNull()) {
                done.answer.size = shown;
                done.answer.swatches = Poster::swatches(small);
            }
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, done] {
                if (self)
                    self->finishPicture(done);
            },
            Qt::QueuedConnection);
    });
}

void PackArt::finishPicture(const Picture& job)
{
    m_fetching--;
    Answer found = job.answer;
    if (!found.size.isValid() && job.first) {
        found = *job.first;
    } else if (!found.size.isValid()) {
        // Not there right now. The answer stays, and the picture is tried again in a few hours.
        found.at = QDateTime::currentMSecsSinceEpoch();
    } else if (!found.logo && Poster::fit(found.size) != Poster::Fit::Fill) {
        Picture next = job;
        if (!next.first)
            next.first = std::make_shared<const Answer>(found);
        if (!next.others.isEmpty()) {
            next.answer.lead = next.first->picture;
            next.answer.picture = next.others.takeFirst();
            next.answer.size = QSize();
            next.answer.swatches.clear();
            m_pictures.prepend(next);
            nextPicture();
            return;
        }
        found = *next.first;
    }
    settle(job.type, job.project, found);
    nextPicture();
}

}  // namespace Portal
