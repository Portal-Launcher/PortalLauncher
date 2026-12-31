// SPDX-License-Identifier: GPL-3.0-only
#include "ShellSetup.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThreadPool>
#include <QtConcurrentRun>

#include "Application.h"
#include "DiscoverBackend.h"
#include "DiscoverJob.h"
#include "HardwareInfo.h"
#include "InstanceItem.h"
#include "InstanceList.h"
#include "OnboardingImport.h"
#include "ShellAccounts.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellCatalog.h"
#include "ShellLibrary.h"
#include "ShellNull.h"
#include "ShellWindow.h"
#include "discover/DiscoverParse.h"
#include "minecraft/auth/AccountList.h"
#include "onboarding/FirstRun.h"
#include "onboarding/MemoryAdvice.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

const QString kFresh = QStringLiteral("fresh");
const QString kReturning = QStringLiteral("returning");
const QString kImport = QStringLiteral("import");

// How many popular packs the first-instance step offers.
constexpr int kPackCount = 6;

}  // namespace

Setup::Setup(Window* window) : QObject(window), m_window(window), m_importer(new OnboardingImport(this))
{
    connect(&m_hardwareWatcher, &QFutureWatcher<Onboarding::Hardware>::finished, this, [this] {
        const Onboarding::Hardware hw = m_hardwareWatcher.result();
        m_hardware = QVariantMap{ { "cpu", hw.cpu },         { "cores", hw.cores },   { "threads", hw.threads },
                                  { "gpu", hw.gpu },         { "vramMb", hw.vramMb }, { "memoryMb", static_cast<double>(hw.memoryMb) } };
        emit hardwareChanged();
    });
    wire();
    // The classic window has a first run of its own.
    if (window->behindClassic())
        return;

    SettingsObject* settings = APPLICATION->settings();
    settings->getOrRegisterSetting(Onboarding::kSeenKey, QString());
    const Onboarding::Facts facts{ settings->get(Onboarding::kSeenKey).toString(), APPLICATION->instances()->count(),
                                   APPLICATION->accounts()->count() };
    switch (Onboarding::decide(facts)) {
        case Onboarding::Variant::Fresh:
            m_variant = kFresh;
            m_needed = true;
            // Until the flow is finished or skipped, it comes back on the next start.
            settings->set(Onboarding::kSeenKey, QString::fromLatin1(Onboarding::kStarted));
            startFresh(facts.seen.isEmpty());
            break;
        case Onboarding::Variant::Returning:
            m_variant = kReturning;
            m_needed = true;
            break;
        case Onboarding::Variant::None:
            break;
    }
}

Setup::~Setup() = default;

void Setup::wire()
{
    Accounts* accounts = m_window->accounts();
    connect(accounts, &Accounts::changed, this, &Setup::signInChanged);
    connect(accounts, &Accounts::changed, this, &Setup::neededChanged);
    connect(accounts, &Accounts::signInChanged, this, &Setup::signInChanged);
    connect(accounts, &Accounts::signedIn, this, [this](const QString& accountId) {
        // Somebody who asked for a different account wants that one to play.
        if (m_another && m_needed)
            m_window->accounts()->setDefault(accountId);
        m_another = false;
        emit signInChanged();
    });

    connect(m_window->catalog(), &Catalog::versionsChanged, this, &Setup::latestChanged);
    connect(this, &Setup::latestChanged, this, &Setup::vanillaCoverChanged);
    connect(m_window->catalog(), &Catalog::versionsChanged, this, [this] {
        if (m_needed && m_variant == kFresh)
            fetchVersionArt();
    });

    Library* library = m_window->library();
    connect(library, &Library::created, this, [this](QObject* instance) {
        if (!m_makingVanilla)
            return;
        m_makingVanilla = false;
        if (auto* item = qobject_cast<InstanceItem*>(instance))
            m_first.insert(QStringLiteral("instanceId"), item->instanceId());
        setFirstProgress(1, tr("Anything the game still needs is downloaded the first time you press Play."));
        setFirst(QStringLiteral("ready"));
    });
    connect(library, &Library::createFailed, this, [this](const QString& reason) {
        if (!m_makingVanilla)
            return;
        m_makingVanilla = false;
        setFirst(QStringLiteral("failed"), reason);
    });

    connect(m_importer, &OnboardingImport::imported, this, [this](int count) {
        // The flow lets you move on while instances are still coming in; say when they are here.
        if (m_needed)
            return;
        Notices::Notice n;
        n.key = QStringLiteral("imported");
        n.act = Notices::Act::See;
        n.weight = Notices::Weight::Now;
        n.icon = QStringLiteral("package-check");
        n.title = tr("%n instance(s) imported from other launchers", nullptr, count);
        n.button = tr("Show");
        n.page = QStringLiteral("library");
        n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
        NoticeCentre::outcome(m_importer->startedAt(), QStringLiteral("success"), n);
    });
}

void Setup::setNeeded(bool on)
{
    if (on == m_needed)
        return;
    if (on) {
        begin(m_variant);
        return;
    }
    m_needed = false;
    emit neededChanged();
}

QVariantMap Setup::existing() const
{
    const QVariantMap active = m_window->accounts()->active().toMap();
    return { { "instances", APPLICATION->instances()->count() },
             { "accounts", m_window->accounts()->count() },
             { "accountName", active.value(QStringLiteral("name")).toString() } };
}

// ---------------------------------------------------------------- signing in

QString Setup::signInState() const
{
    const Accounts* accounts = m_window->accounts();
    const QString state = accounts->signInState();
    if (state == QLatin1String("waiting"))
        return accounts->signInCode().isEmpty() ? QStringLiteral("opening") : QStringLiteral("waiting");
    if (state == QLatin1String("failed"))
        return state;
    if (!m_another && !accounts->active().toMap().isEmpty())
        return QStringLiteral("done");
    return QStringLiteral("idle");
}

QString Setup::deviceCode() const
{
    return m_window->accounts()->signInCode();
}

QString Setup::verifyUrl() const
{
    QString url = m_window->accounts()->signInUrl();
    if (url.isEmpty())
        return QStringLiteral("microsoft.com/link");
    url.remove(QStringLiteral("https://")).remove(QStringLiteral("www."));
    return url;
}

QString Setup::signInError() const
{
    return m_window->accounts()->signInError();
}

QVariant Setup::account() const
{
    const QVariantMap active = m_window->accounts()->active().toMap();
    if (active.isEmpty() || m_another)
        return jsNull();
    return QVariantMap{ { "name", active.value(QStringLiteral("name")) }, { "face", active.value(QStringLiteral("head")) } };
}

void Setup::signIn()
{
    m_codeCopied = false;
    m_window->accounts()->beginSignIn();
    emit signInChanged();
}

void Setup::cancelSignIn()
{
    m_window->accounts()->cancelSignIn();
    // No other account after all: the one that is signed in is the one to play with.
    m_another = false;
    emit signInChanged();
}

void Setup::signOut()
{
    m_another = true;
    emit signInChanged();
}

void Setup::openVerifyPage()
{
    m_window->accounts()->openSignInPage();
}

void Setup::copyCode()
{
    m_window->accounts()->copySignInCode();
    m_codeCopied = true;
    emit signInChanged();
}

// ---------------------------------------------------------------- bringing instances in

QObject* Setup::importer() const
{
    return m_importer;
}

// ---------------------------------------------------------------- this PC

void Setup::readHardware()
{
    if (!m_hardware.isEmpty() || m_hardwareWatcher.isRunning())
        return;
    m_hardwareWatcher.setFuture(QtConcurrent::run(QThreadPool::globalInstance(), [] { return Onboarding::readHardware(); }));
}

void Setup::adjustMemory()
{
    Setting* setting = APPLICATION->settings()->getSetting(QStringLiteral("MaxMemAlloc")).get();
    if (!setting)
        return;
    const int wanted =
        Onboarding::firstRunMemory(static_cast<qint64>(HardwareInfo::totalRamMiB()), setting->get().toInt(), setting->defValue().toInt());
    if (wanted <= 0)
        return;
    // Written down that it was Portal, so it never counts as a limit the player set.
    APPLICATION->settings()->set(QStringLiteral("MemoryByPortal"), wanted);
    APPLICATION->settings()->set(QStringLiteral("MaxMemAlloc"), wanted);
    m_memoryAdjusted = true;
}

// ---------------------------------------------------------------- the first instance

QString Setup::latestVersion() const
{
    const QVariantList versions = m_window->catalog()->versions();
    for (const QVariant& entry : versions) {
        const QVariantMap version = entry.toMap();
        if (version.value(QStringLiteral("kind")).toString() == QLatin1String("release"))
            return version.value(QStringLiteral("id")).toString();
    }
    return {};
}

QUrl Setup::vanillaCover() const
{
    if (!m_versionArt.isEmpty() && m_versionArtFor == latestVersion())
        return m_versionArt;
    const Library* library = m_window->library();
    const QString art = QStringLiteral("snowy-taiga");
    return library->artNames().contains(art) ? library->artUrl(art) : library->defaultCoverFor(QStringLiteral("Minecraft"));
}

namespace {
const QString kMojangContent = QStringLiteral("https://launchercontent.mojang.com");

// The picture for a release in the Java patch notes Mojang's launcher shows. A
// hotfix the notes have no entry for yet gets the picture of the release before
// it, since both belong to the same drop.
QString versionArtIn(const QByteArray& feed, const QString& version)
{
    const QJsonArray entries = QJsonDocument::fromJson(feed).object().value(QStringLiteral("entries")).toArray();
    QString fallback;
    for (const QJsonValue& value : entries) {
        const QJsonObject entry = value.toObject();
        if (entry.value(QStringLiteral("type")).toString() != QLatin1String("release"))
            continue;
        const QString image = entry.value(QStringLiteral("image")).toObject().value(QStringLiteral("url")).toString();
        if (image.isEmpty())
            continue;
        const QString address = image.startsWith(QLatin1String("https://")) ? image : image.startsWith(QLatin1Char('/')) ? kMojangContent + image : QString();
        if (address.isEmpty())
            continue;
        const QString name = entry.value(QStringLiteral("version")).toString();
        if (name == version)
            return address;
        if (fallback.isEmpty() && version.startsWith(name + QLatin1Char('.')))
            fallback = address;
    }
    return fallback;
}
}  // namespace

void Setup::fetchVersionArt()
{
    const QString version = latestVersion();
    if (version.isEmpty() || version == m_versionArtFor || m_versionArtBusy || !APPLICATION || !APPLICATION->network())
        return;
    m_versionArtBusy = true;

    QNetworkRequest request(QUrl(kMojangContent + QStringLiteral("/v2/javaPatchNotes.json")));
    request.setTransferTimeout(15000);
    QNetworkReply* reply = APPLICATION->network()->get(request);
    // The list is a few hundred kilobytes; something far bigger is not it.
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > 8 * 1024 * 1024)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, version] {
        reply->deleteLater();
        m_versionArtBusy = false;
        if (reply->error() != QNetworkReply::NoError)
            return;  // the stand-in stays, and the next time setup shows it asks again
        m_versionArtFor = version;
        const QString address = versionArtIn(reply->readAll(), version);
        m_versionArt = address.isEmpty() ? QUrl() : QUrl(Discovery::imageUrl(address));
        emit vanillaCoverChanged();
        // The list of versions moved on while this was out.
        if (latestVersion() != version)
            fetchVersionArt();
    });
}

QVariant Setup::first() const
{
    return m_first.isEmpty() ? jsNull() : QVariant(m_first);
}

bool Setup::firstCancellable() const
{
    return m_firstState == QLatin1String("downloading") && m_job;
}

void Setup::setFirst(const QString& state, const QString& error)
{
    m_firstState = state;
    m_firstError = error;
    emit firstChanged();
}

void Setup::setFirstProgress(double progress, const QString& detail)
{
    m_firstProgress = progress;
    m_firstDetail = detail;
    emit firstProgressChanged();
}

void Setup::loadPacks()
{
    if (m_packsState == QLatin1String("loading") || m_packsState == QLatin1String("ready"))
        return;
    // Discover is made the first time something asks for it, here as on its page.
    Discover* discover = Discover::active();
    if (!discover || discover->parent() != m_window) {
        discover = new Discover(m_window->library(), m_window->app(), m_window);
    }
    connect(discover, &Discover::frontChanged, this, &Setup::adoptPacks, Qt::UniqueConnection);
    m_packsState = QStringLiteral("loading");
    emit packsChanged();
    discover->loadFront(QStringLiteral("modpack"));
    adoptPacks();
}

void Setup::adoptPacks()
{
    Discover* discover = Discover::active();
    if (!discover || m_packsState != QLatin1String("loading"))
        return;
    const QString state = discover->frontState();
    if (state == QLatin1String("error")) {
        m_packsState = state;
        emit packsChanged();
        return;
    }
    if (state != QLatin1String("ready"))
        return;

    QVariantList rows;
    const QVariantList sections = discover->front().value(QStringLiteral("sections")).toList();
    for (const QVariant& entry : sections) {
        const QVariantMap section = entry.toMap();
        if (section.value(QStringLiteral("key")).toString() == QLatin1String("downloads"))
            rows = section.value(QStringLiteral("items")).toList();
    }
    QVariantList packs;
    for (const QVariant& entry : std::as_const(rows)) {
        const QVariantMap hit = entry.toMap();
        // The page may have been showing another kind of content when the answer came.
        if (hit.value(QStringLiteral("type")).toString() != QLatin1String("modpack"))
            continue;
        const QStringList versions = hit.value(QStringLiteral("gameVersions")).toStringList();
        const QStringList loaders = hit.value(QStringLiteral("loaders")).toStringList();
        const QString cover = hit.value(QStringLiteral("cover")).toString();
        packs.append(QVariantMap{ { "packId", hit.value(QStringLiteral("id")) },
                                  { "name", hit.value(QStringLiteral("title")) },
                                  { "mcVersion", versions.isEmpty() ? QString() : versions.first() },
                                  { "loader", loaders.isEmpty() ? QString() : discover->loaderLabel(loaders.first()) },
                                  { "cover", cover.isEmpty() ? hit.value(QStringLiteral("icon")) : QVariant(cover) },
                                  { "downloads", hit.value(QStringLiteral("downloads")) } });
        if (packs.size() == kPackCount)
            break;
    }
    if (packs.isEmpty())
        return;
    m_packs = packs;
    m_packsState = QStringLiteral("ready");
    emit packsChanged();
}

void Setup::createFirst(const QString& packId)
{
    if (m_firstState == QLatin1String("downloading"))
        return;
    m_firstPlayed = false;
    m_job.clear();

    if (packId.isEmpty()) {
        Library* library = m_window->library();
        const QString version = latestVersion();
        m_first = QVariantMap{ { "name", version.isEmpty() ? tr("Minecraft") : tr("Minecraft %1").arg(version) },
                               { "mcVersion", version },
                               { "loader", QStringLiteral("Vanilla") },
                               { "cover", vanillaCover() },
                               { "instanceId", QString() },
                               { "pack", false } };
        if (version.isEmpty()) {
            setFirst(QStringLiteral("failed"), tr("The list of Minecraft versions hasn't loaded yet. Check your connection and try again."));
            return;
        }
        if (library->creating()) {
            setFirst(QStringLiteral("failed"), tr("Another instance is being created right now. Try again in a moment."));
            return;
        }
        const bool fetches = APPLICATION->settings()->get("DownloadGameFilesDuringInstanceCreation").toBool();
        m_makingVanilla = true;
        setFirstProgress(-1, fetches ? tr("Creating the instance and downloading the game") : tr("Creating the instance"));
        setFirst(QStringLiteral("downloading"));
        library->create(QVariantMap{ { "name", m_first.value(QStringLiteral("name")) },
                                     { "mcVersion", version },
                                     { "loader", QStringLiteral("Vanilla") } });
        return;
    }

    QVariantMap pack;
    for (const QVariant& entry : std::as_const(m_packs)) {
        if (entry.toMap().value(QStringLiteral("packId")).toString() == packId)
            pack = entry.toMap();
    }
    Discover* discover = Discover::active();
    if (pack.isEmpty() || !discover)
        return;
    m_first = QVariantMap{ { "name", pack.value(QStringLiteral("name")) },     { "mcVersion", pack.value(QStringLiteral("mcVersion")) },
                           { "loader", pack.value(QStringLiteral("loader")) }, { "cover", pack.value(QStringLiteral("cover")) },
                           { "instanceId", QString() },                        { "pack", true } };
    m_job = qobject_cast<DiscoverJob*>(discover->install(packId, QString(), QString()));
    if (!m_job) {
        setFirst(QStringLiteral("failed"), tr("The download could not be started."));
        return;
    }
    connect(m_job, &DiscoverJob::changed, this, &Setup::watchJob, Qt::UniqueConnection);
    setFirstProgress(m_job->progress(), m_job->stage());
    setFirst(QStringLiteral("downloading"));
    watchJob();
}

void Setup::watchJob()
{
    if (!m_job || m_firstState != QLatin1String("downloading"))
        return;
    const QString phase = m_job->phase();
    if (phase == QLatin1String("done")) {
        m_first.insert(QStringLiteral("instanceId"), m_job->instanceId());
        setFirstProgress(1, tr("Downloaded and set up."));
        setFirst(QStringLiteral("ready"));
    } else if (phase == QLatin1String("failed")) {
        setFirst(QStringLiteral("failed"), m_job->error());
    } else if (phase == QLatin1String("blocked")) {
        // Some files of this pack have to be fetched by hand; Discover's downloads list walks through that.
        setFirst(QStringLiteral("failed"), tr("This pack needs a few files downloaded by hand. It is waiting in Discover, under downloads."));
    } else {
        setFirstProgress(m_job->progress(), m_job->stage());
    }
}

void Setup::cancelFirst()
{
    if (m_makingVanilla)
        return;
    if (m_job && m_firstState == QLatin1String("downloading") && Discover::active())
        Discover::active()->cancel(m_job);
    m_job.clear();
    m_first.clear();
    m_firstPlayed = false;
    setFirstProgress(-1, QString());
    setFirst(QStringLiteral("idle"));
}

void Setup::playFirst()
{
    Library* library = m_window->library();
    InstanceItem* item = library->itemFor(m_first.value(QStringLiteral("instanceId")).toString());
    // Without an account there is nothing to start the game with; the interface offers Continue instead.
    if (!item || m_firstState != QLatin1String("ready") || m_window->accounts()->count() == 0)
        return;
    library->launch(item);
    m_firstPlayed = true;
    emit firstChanged();
}

// ---------------------------------------------------------------- showing and leaving

void Setup::startFresh(bool firstTime)
{
    m_another = false;
    m_codeCopied = false;
    m_importer->reset();
    m_importer->scan();
    readHardware();
    // Only the very first run decides for the person; a later look leaves their settings alone.
    if (firstTime)
        adjustMemory();
    fetchVersionArt();
    if (m_firstState != QLatin1String("downloading")) {
        m_first.clear();
        m_firstPlayed = false;
        m_firstProgress = -1;
        m_firstDetail.clear();
        m_firstError.clear();
        m_firstState = QStringLiteral("idle");
    }
}

void Setup::begin(const QString& kind)
{
    const QString variant = kind == kReturning ? kReturning : kind == kImport ? kImport : kFresh;
    // A flow that is up is taken down first, so the interface builds the new one from scratch.
    if (m_needed) {
        m_needed = false;
        emit neededChanged();
    }
    m_variant = variant;
    if (variant == kImport) {
        m_importer->reset();
        m_importer->scan();
    } else if (variant == kFresh) {
        startFresh(false);
    }
    m_needed = true;
    emit neededChanged();
    emit signInChanged();
    emit firstChanged();
    emit firstProgressChanged();
}

void Setup::finish()
{
    if (!m_needed)
        return;
    m_needed = false;
    const bool fresh = m_variant == kFresh;
    if (m_variant != kImport)
        APPLICATION->settings()->set(Onboarding::kSeenKey, m_variant);
    emit neededChanged();
    emit finished();
    // A new user lands on Home, where the instance setup just made is the first thing shown.
    if (fresh)
        emit m_window->app()->navigateRequested(QStringLiteral("home"), QVariantMap());
}

}  // namespace Portal
