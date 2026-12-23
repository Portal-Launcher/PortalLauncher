// SPDX-License-Identifier: GPL-3.0-only
#include "SettingsJavaGet.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "SysInfo.h"
#include "java/JavaCare.h"
#include "java/download/ArchiveDownloadTask.h"
#include "java/download/ManifestDownloadTask.h"
#include "java/download/SymlinkTask.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/VersionFile.h"
#include "tasks/SequentialTask.h"

namespace Portal {

namespace {

const QString temurin = QStringLiteral("net.adoptium.java");
const QString zulu = QStringLiteral("com.azul.java");

// The reason as part of a longer sentence.
QString withoutStop(const QString& reason)
{
    QString out = reason.trimmed();
    while (out.endsWith(QLatin1Char('.')))
        out.chop(1);
    return out;
}

}  // namespace

JavaGet::JavaGet(QObject* parent) : QObject(parent), m_vendor(temurin) {}

JavaGet::~JavaGet()
{
    // What has arrived stays aside, and the next try goes on from there.
    if (m_download && m_download->isRunning()) {
        m_download->disconnect(this);
        m_download->abort();
    }
}

JavaGet* JavaGet::of(QObject* window, App* app)
{
    if (!window)
        return nullptr;
    if (auto* there = window->findChild<JavaGet*>(QString(), Qt::FindDirectChildrenOnly))
        return there;
    return new JavaGet(window);
}

// The launcher's own automatic download uses Mojang's builds, so those are not
// offered again here; these two publish every version for every kind of PC.
QVariantList JavaGet::vendors() const
{
    return { QVariantMap{ { "value", temurin }, { "label", tr("Eclipse Temurin") } }, QVariantMap{ { "value", zulu }, { "label", tr("Azul Zulu") } } };
}

int JavaGet::majorOf(const QString& id)
{
    static const QRegularExpression digits(QStringLiteral("^java(\\d+)$"));
    const QRegularExpressionMatch match = digits.match(id);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

QString JavaGet::labelOf(const QString& id)
{
    const int major = majorOf(id);
    return major > 0 ? tr("Java %1").arg(major) : id;
}

Java::MetadataPtr JavaGet::newestFor(const QList<Java::MetadataPtr>& all, const QString& system)
{
    return JavaCare::newestFor(all, system);
}

void JavaGet::setState(const QString& state, const QString& error)
{
    m_state = state;
    m_error = error;
    emit changed();
}

void JavaGet::setVendor(const QString& vendor)
{
    if (vendor == m_vendor || m_state == QLatin1String("downloading"))
        return;
    m_vendor = vendor;
    m_major.clear();
    m_majors.clear();
    m_build.reset();
    load();
}

void JavaGet::setMajor(const QString& major)
{
    if (major == m_major || m_state == QLatin1String("downloading"))
        return;
    m_major = major;
    m_build.reset();
    emit changed();
    loadBuild();
}

QString JavaGet::build() const
{
    return m_build ? m_build->version.toString() : QString();
}

bool JavaGet::present() const
{
    // The folder alone is not enough: one without its program is a broken one, and is downloaded again.
    return m_build && !JavaCare::programIn(FS::PathCombine(APPLICATION->javaPath(), m_build->m_name)).isEmpty();
}

void JavaGet::load()
{
    if (m_state == QLatin1String("downloading"))
        return;
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(m_vendor);
    const int run = ++m_run;
    m_build.reset();
    setState(QStringLiteral("listing"));
    m_listTask = list->getLoadTask(true);
    if (!m_listTask) {
        listArrived(run);
        return;
    }
    connect(m_listTask.get(), &Task::finished, this, [this, run] { listArrived(run); });
    if (!m_listTask->isRunning())
        m_listTask->start();
}

void JavaGet::listArrived(int run)
{
    if (run != m_run)
        return;
    const Meta::VersionList::Ptr list = APPLICATION->metadataIndex()->get(m_vendor);
    struct Entry {
        int major;
        QString id;
    };
    QList<Entry> found;
    for (const Meta::Version::Ptr& version : list->versions()) {
        const QString id = version->descriptor();
        if (majorOf(id) > 0)
            found.append({ majorOf(id), id });
    }
    std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) { return a.major > b.major; });

    m_majors.clear();
    for (const Entry& entry : std::as_const(found))
        m_majors.append(QVariantMap{ { "value", entry.id }, { "label", labelOf(entry.id) }, { "major", entry.major } });
    if (m_majors.isEmpty()) {
        setState(QStringLiteral("failed"), tr("The list of Java versions could not be read. Check your connection and try again."));
        return;
    }

    // What current Minecraft runs on is the likeliest thing to be after.
    const bool keeps = std::any_of(found.cbegin(), found.cend(), [this](const Entry& e) { return e.id == m_major; });
    if (!keeps) {
        const auto usual = std::find_if(found.cbegin(), found.cend(), [](const Entry& e) { return e.major == 21; });
        m_major = usual != found.cend() ? usual->id : found.first().id;
    }
    emit changed();
    loadBuild();
}

void JavaGet::loadBuild()
{
    if (m_major.isEmpty())
        return;
    const int run = ++m_run;
    setState(QStringLiteral("listing"));
    m_buildTask = APPLICATION->metadataIndex()->loadVersion(m_vendor, m_major, Net::Mode::Online, false);
    if (!m_buildTask) {
        buildArrived(run);
        return;
    }
    connect(m_buildTask.get(), &Task::finished, this, [this, run] { buildArrived(run); });
    if (!m_buildTask->isRunning())
        m_buildTask->start();
}

void JavaGet::buildArrived(int run)
{
    if (run != m_run)
        return;
    const Meta::Version::Ptr version = APPLICATION->metadataIndex()->get(m_vendor, m_major);
    m_build.reset();
    if (version && version->data())
        m_build = newestFor(version->data()->runtimes, SysInfo::getSupportedJavaArchitecture());
    if (!m_build) {
        const bool read = version && version->data();
        setState(QStringLiteral("failed"), read ? tr("%1 is not published for this kind of PC. Try another version or maker.").arg(labelOf(m_major))
                                                : tr("The builds of %1 could not be read. Check your connection and try again.").arg(labelOf(m_major)));
        return;
    }
    setState(QStringLiteral("ready"));
}

void JavaGet::download()
{
    if (!m_build || m_state == QLatin1String("downloading") || present())
        return;
    m_target = FS::PathCombine(APPLICATION->javaPath(), m_build->m_name);
    switch (m_build->downloadType) {
        case Java::DownloadType::Manifest:
            m_download = makeShared<Java::ManifestDownloadTask>(m_build->url, m_target, m_build->checksumType, m_build->checksumHash);
            break;
        case Java::DownloadType::Archive:
            m_download = makeShared<Java::ArchiveDownloadTask>(m_build->url, m_target, m_build->checksumType, m_build->checksumHash);
            break;
        case Java::DownloadType::Unknown:
            setState(QStringLiteral("failed"), tr("This build is packed in a way Portal does not know how to unpack."));
            return;
    }
    m_since = QDateTime::currentMSecsSinceEpoch();
    NoticeCentre::settle(QStringLiteral("java.get"));
    m_step = tr("Downloading");
    m_progress = -1;
    emit progressChanged();
    setState(QStringLiteral("downloading"));

    Task* const arriving = m_download.get();
#if defined(Q_OS_MACOS)
    // A Mac's Java lies in Contents/Home. Links to it are put where every other Java has its program, as the automatic
    // download does: without them the Java is on the disk and in no list.
    auto both = makeShared<SequentialTask>(tr("Install Java"));
    both->addTask(m_download);
    both->addTask(makeShared<Java::SymlinkTask>(m_target));
    m_download = both;
#endif

    connect(arriving, &Task::progress, this, [this](qint64 current, qint64 total) {
        const double now = total > 0 ? std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0) : -1;
        // A step of half a percent is as fine as the bar can show.
        if (now >= 0 && m_progress >= 0 && std::abs(now - m_progress) < 0.005)
            return;
        m_progress = now;
        emit progressChanged();
    });
    // The task's own words are written for a log ("Executing 1 task(s)..."); the page
    // only needs to know which of the two halves it is in.
    connect(arriving, &Task::status, this, [this](const QString& status) {
        const QString step = status.contains(QLatin1String("xtract"), Qt::CaseInsensitive) ? tr("Unpacking") : tr("Downloading");
        if (step == m_step)
            return;
        m_step = step;
        emit progressChanged();
    });
    connect(m_download.get(), &Task::succeeded, this, [this] { finish(true, QString()); });
    connect(m_download.get(), &Task::failed, this, [this](const QString& reason) { finish(false, reason); });
    connect(m_download.get(), &Task::aborted, this, [this] { finish(false, QString()); });
    QMetaObject::invokeMethod(m_download.get(), &Task::start, Qt::QueuedConnection);
}

void JavaGet::finish(bool ok, const QString& reason)
{
    if (!m_download)
        return;
    m_download->disconnect(this);
    m_download.reset();
    const QString name = m_build ? labelOf(m_major) + QStringLiteral(" (") + build() + QLatin1Char(')') : QString();
    if (ok) {
        setState(QStringLiteral("done"));
        emit installed(name);
        // Said as well: a download takes a while, and the page may not be open any more.
        Notices::Notice n = notice();
        n.act = Notices::Act::See;
        n.title = tr("%1 is ready").arg(name);
        n.detail = tr("It is in the list under \"Use this Java instead\".");
        n.button = tr("Show");
        NoticeCentre::outcome(m_since, QStringLiteral("success"), n);
        return;
    }
    if (reason.isEmpty()) {
        setState(QStringLiteral("ready"));
        return;
    }
    setState(QStringLiteral("failed"), tr("The download did not finish: %1. Try again to go on where it stopped, or pick another maker.").arg(withoutStop(reason)));
    // The page says so itself to whoever is still there.
    if (NoticeCentre::quick(m_since))
        return;
    Notices::Notice n = notice();
    n.act = Notices::Act::Fix;
    n.title = tr("%1 did not download").arg(name);
    n.detail = withoutStop(reason) + QLatin1Char('.');
    n.button = tr("Show");
    NoticeCentre::outcome(m_since, QStringLiteral("error"), n);
}

Notices::Notice JavaGet::notice() const
{
    Notices::Notice n;
    n.key = QStringLiteral("java.get");
    n.weight = Notices::Weight::Now;
    n.icon = QStringLiteral("coffee");
    n.page = QStringLiteral("settings");
    n.args = { { "section", "minecraft" } };
    n.until = QDateTime::currentMSecsSinceEpoch() + 7 * 24 * 3600 * 1000LL;
    return n;
}

void JavaGet::cancel()
{
    if (m_download && m_download->isRunning())
        m_download->abort();
}

void JavaGet::acknowledge()
{
    if (m_state == QLatin1String("done") || (m_state == QLatin1String("failed") && m_build))
        setState(QStringLiteral("ready"));
}

}  // namespace Portal
