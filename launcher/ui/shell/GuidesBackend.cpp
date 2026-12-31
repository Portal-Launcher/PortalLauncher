// SPDX-License-Identifier: GPL-3.0-only
#include "GuidesBackend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"
#include "ShellApp.h"
#include "ShellWindow.h"
#include "discover/DiscoverFetch.h"
#include "portalsettings/HelpPages.h"
#include "settings/SettingsObject.h"
#include "translations/TranslationsModel.h"

namespace Portal {

namespace {

constexpr qint64 kWeek = 7LL * 24 * 3600 * 1000;
constexpr qsizetype kLargest = 2 * 1024 * 1024;

// The languages the site speaks, by the name the launcher has for each (i18n/languages.json, "path").
QString sitePath(const QString& language)
{
    static const QHash<QString, QString> paths = { { QStringLiteral("es"), QStringLiteral("es") },       { QStringLiteral("pt_BR"), QStringLiteral("pt-br") },
                                                   { QStringLiteral("fr"), QStringLiteral("fr") },       { QStringLiteral("de"), QStringLiteral("de") },
                                                   { QStringLiteral("ru"), QStringLiteral("ru") },       { QStringLiteral("zh_CN"), QStringLiteral("zh-cn") },
                                                   { QStringLiteral("ja"), QStringLiteral("ja") },       { QStringLiteral("ko"), QStringLiteral("ko") } };
    return paths.value(language);
}

QString system()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("mac");
#else
    return QStringLiteral("linux");
#endif
}

}  // namespace

Guides::Guides(QObject* parent) : QObject(parent) {}

Guides* Guides::of(QObject* window)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<Guides*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new Guides(window);
}

QString Guides::file() const
{
    return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("cache"), QStringLiteral("help"), (m_path.isEmpty() ? QStringLiteral("en") : m_path) + QStringLiteral(".json"));
}

void Guides::take(const PortalSettings::HelpIndex& index)
{
    m_index = index;
    m_revision++;
    emit changed();
}

void Guides::ready()
{
    if (m_ready)
        return;
    m_ready = true;
    m_path = APPLICATION->translations() ? sitePath(APPLICATION->translations()->selectedLanguage()) : QString();
    QFile bundled(QStringLiteral(":/documents/help.json"));
    PortalSettings::HelpIndex index = bundled.open(QIODevice::ReadOnly) ? PortalSettings::readHelpIndex(bundled.readAll()) : PortalSettings::HelpIndex();
    if (QFile kept(file()); kept.open(QIODevice::ReadOnly)) {
        const QJsonObject wrapped = QJsonDocument::fromJson(kept.readAll()).object();
        const PortalSettings::HelpIndex newer = PortalSettings::readHelpIndex(QJsonDocument(wrapped.value(QLatin1String("list")).toObject()).toJson(QJsonDocument::Compact));
        if (!newer.empty())
            index = newer;
    }
    m_index = index;
    refresh();
}

void Guides::refresh()
{
    if (m_asking || !BuildConfig.HELP_URL.startsWith(QLatin1String("https://")))
        return;
    QJsonObject kept;
    if (QFile in(file()); in.open(QIODevice::ReadOnly))
        kept = QJsonDocument::fromJson(in.readAll()).object();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 last = static_cast<qint64>(kept.value(QLatin1String("at")).toDouble());
    if (last > 0 && last <= now && now - last < kWeek)
        return;
    m_asking = true;
    QUrl url(BuildConfig.HELP_URL.arg(QString()));
    url.setPath((m_path.isEmpty() ? QString() : QLatin1Char('/') + m_path) + QStringLiteral("/help.json"));
    Discovery::fetchNewer(this, url, kept.value(QLatin1String("tag")).toString().toUtf8(), [this, kept, now](const Discovery::Reply& reply) mutable {
        m_asking = false;
        if (!reply.ok || reply.body.size() > kLargest)
            return;
        if (reply.status != 304) {
            const PortalSettings::HelpIndex index = PortalSettings::readHelpIndex(reply.body);
            // Not a list this Portal can read: what it has stays, and it is not asked again for a week.
            if (!index.empty()) {
                kept.insert(QLatin1String("list"), QJsonDocument::fromJson(reply.body).object());
                kept.insert(QLatin1String("tag"), QString::fromUtf8(reply.tag));
                take(index);
            }
        }
        kept.insert(QLatin1String("at"), static_cast<double>(now));
        QDir().mkpath(QFileInfo(file()).absolutePath());
        QSaveFile out(file());
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(kept).toJson(QJsonDocument::Compact));
            out.commit();
        }
    });
}

QVariantList Guides::find(const QString& typed, int most)
{
    ready();
    QVariantList out;
    const QList<PortalSettings::GuideHit> hits = m_index.find(typed, most);
    for (const PortalSettings::GuideHit& hit : hits) {
        const PortalSettings::Guide& guide = m_index.guides.at(hit.index);
        out.append(QVariantMap{ { "slug", guide.slug }, { "title", guide.title }, { "answer", guide.answer }, { "part", hit.part }, { "at", hit.at }, { "score", hit.score } });
    }
    return out;
}

void Guides::open(const QString& slug, const QString& at)
{
    ready();
    auto* window = qobject_cast<Window*>(parent());
    App* app = window ? window->app() : nullptr;
    if (!app)
        return;
    const PortalSettings::Guide* guide = m_index.guide(slug);
    if (!guide && !PortalSettings::helpArticles().contains(slug)) {
        app->openExternal(BuildConfig.WIKI_URL);
        return;
    }
    // The list a language brings says which guides it has. Without that list the site finds the language itself.
    const bool own = guide && !guide->english && m_index.guides.size() > 0 && !m_path.isEmpty() && QFileInfo::exists(file());
    app->openExternal(PortalSettings::guideUrl(BuildConfig.HELP_URL, own ? m_path : QString(), slug, BuildConfig.versionString(), system(), at));
}

}  // namespace Portal
