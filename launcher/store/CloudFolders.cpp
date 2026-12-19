// SPDX-License-Identifier: GPL-3.0-only
#include "CloudFolders.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>

#include <utility>

namespace CloudFolders {

namespace {

const QString OneDrive = QStringLiteral("OneDrive");
const QString Dropbox = QStringLiteral("Dropbox");
const QString GoogleDrive = QStringLiteral("Google Drive");
const QString ICloud = QStringLiteral("iCloud Drive");
const QString Nextcloud = QStringLiteral("Nextcloud");

QString clean(const QString& path)
{
    return path.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(path));
}

bool inside(const QString& path, const QString& root)
{
    if (root.isEmpty())
        return false;
    const QString top = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
#ifdef Q_OS_LINUX
    constexpr Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
#else
    constexpr Qt::CaseSensitivity sensitivity = Qt::CaseInsensitive;
#endif
    return path.compare(root, sensitivity) == 0 || path.startsWith(top, sensitivity);
}

QByteArray contents(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(1024 * 1024) : QByteArray();
}

// Read each time: it costs nothing, and OneDrive can be signed in to while the launcher runs.
QList<Root> fromEnvironment()
{
    QList<Root> out;
    for (const char* name : { "OneDrive", "OneDriveConsumer", "OneDriveCommercial" }) {
        if (const QString root = clean(qEnvironmentVariable(name)); !root.isEmpty())
            out.append({ root, OneDrive });
    }
    return out;
}

QString inRoots(const QString& path, const QList<Root>& roots)
{
    for (const Root& root : roots) {
        if (inside(path, root.path))
            return root.service;
    }
    return {};
}

const QList<Root>& writtenDown()
{
    static const QList<Root> s_roots = rootsFrom(placesHere());
    return s_roots;
}

}  // namespace

Places placesHere()
{
    Places out;
    out.home = clean(QDir::homePath());
    out.roaming = clean(qEnvironmentVariable("APPDATA"));
    out.local = clean(qEnvironmentVariable("LOCALAPPDATA"));
#ifdef Q_OS_WIN
    QSettings accounts(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\OneDrive\\Accounts"), QSettings::NativeFormat);
    for (const QString& account : accounts.childGroups()) {
        if (const QString folder = clean(accounts.value(account + QStringLiteral("/UserFolder")).toString()); !folder.isEmpty())
            out.oneDrive.append(folder);
    }
#endif
    return out;
}

QList<Root> rootsFrom(const Places& places)
{
    QList<Root> out;
    for (const QString& folder : places.oneDrive) {
        if (!folder.isEmpty())
            out.append({ clean(folder), OneDrive });
    }
    // Dropbox: {"personal": {"path": "..."}, "business": {"path": "..."}}
    QStringList notes;
    for (const QString& base : { places.roaming, places.local }) {
        if (!base.isEmpty())
            notes.append(base + QStringLiteral("/Dropbox/info.json"));
    }
    if (!places.home.isEmpty())
        notes.append(places.home + QStringLiteral("/.dropbox/info.json"));
    for (const QString& note : std::as_const(notes)) {
        const QJsonObject accounts = QJsonDocument::fromJson(contents(note)).object();
        for (const QString& account : accounts.keys()) {
            const QString folder = clean(accounts.value(account).toObject().value(QLatin1String("path")).toString());
            if (!folder.isEmpty())
                out.append({ folder, Dropbox });
        }
    }
    // Nextcloud: a line for each folder, "0\Folders\1\localPath=C:/Users/me/Nextcloud/"
    static const QRegularExpression s_local(QStringLiteral("^[^=\\r\\n]*\\\\localPath=([^\\r\\n]+)"), QRegularExpression::MultilineOption);
    QStringList configs;
    if (!places.roaming.isEmpty())
        configs.append(places.roaming + QStringLiteral("/Nextcloud/nextcloud.cfg"));
    if (!places.home.isEmpty()) {
        configs.append(places.home + QStringLiteral("/.config/Nextcloud/nextcloud.cfg"));
        configs.append(places.home + QStringLiteral("/Library/Preferences/Nextcloud/nextcloud.cfg"));
    }
    for (const QString& config : std::as_const(configs)) {
        auto found = s_local.globalMatch(QString::fromUtf8(contents(config)));
        while (found.hasNext()) {
            if (const QString folder = clean(found.next().captured(1).trimmed()); !folder.isEmpty())
                out.append({ folder, Nextcloud });
        }
    }
    return out;
}

QString byName(const QString& path, const QString& home)
{
    struct Name {
        QRegularExpression shape;
        QString service;
    };
    const auto named = [](const char* shape, const QString& service) {
        return Name{ QRegularExpression(QRegularExpression::anchoredPattern(QString::fromLatin1(shape)),
                                        QRegularExpression::CaseInsensitiveOption),
                     service };
    };
    // Names nobody gives a folder for another reason, wherever they are.
    static const QList<Name> s_anywhere = {
        named("OneDrive( ?- ?.+)?", OneDrive),
        named("Dropbox( \\(.+\\))?", Dropbox),
        named("Google ?Drive( ?[-(].+)?", GoogleDrive),
        named("iCloud ?Drive", ICloud),
        named("com~apple~CloudDocs", ICloud),
        named("MEGAsync", QStringLiteral("MEGA")),
        named("pCloud ?Drive", QStringLiteral("pCloud")),
        named("Proton ?Drive", QStringLiteral("Proton Drive")),
    };
    // Plain words, which only count right in the home folder or at the top of a drive, where the client puts them.
    static const QList<Name> s_atTheTop = {
        named("My Drive", GoogleDrive),
        named("Box( Sync)?", QStringLiteral("Box")),
        named("MEGA", QStringLiteral("MEGA")),
        named("Nextcloud", Nextcloud),
        named("ownCloud", QStringLiteral("ownCloud")),
    };
    const QString whole = clean(path);
    const QStringList parts = whole.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        for (const Name& name : s_anywhere) {
            if (name.shape.match(part).hasMatch())
                return name.service;
        }
    }
    QString top;
    if (const QString root = clean(home); inside(whole, root))
        top = whole.mid(root.size()).section(QLatin1Char('/'), 0, 0, QString::SectionSkipEmpty);
    else if (parts.size() > 1 && parts.first().endsWith(QLatin1Char(':')))
        top = parts.at(1);
    if (top.isEmpty())
        return {};
    for (const Name& name : s_atTheTop) {
        if (name.shape.match(top).hasMatch())
            return name.service;
    }
    return {};
}

QString serviceOf(const QString& path)
{
    const QString whole = clean(QFileInfo(path).absoluteFilePath());
    if (const QString service = inRoots(whole, fromEnvironment()); !service.isEmpty())
        return service;
    if (const QString service = inRoots(whole, writtenDown()); !service.isEmpty())
        return service;
    return byName(whole, QDir::homePath());
}

QString look(const QString& path)
{
    if (const QString service = serviceOf(path); !service.isEmpty())
        return service;
    QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty())
        real = QFileInfo(path).absoluteFilePath();
    else if (const QString service = serviceOf(real); !service.isEmpty())
        return service;
    // Google Drive can be a drive of its own, with that name on it.
    if (QStorageInfo(real).name().startsWith(GoogleDrive, Qt::CaseInsensitive))
        return GoogleDrive;
    // A Dropbox that was given another name still has its own cache at the top.
    QString at = real;
    while (true) {
        if (QFileInfo::exists(QDir(at).filePath(QStringLiteral(".dropbox.cache"))))
            return Dropbox;
        const QString up = QFileInfo(at).path();
        if (up == at)
            return {};
        at = up;
    }
}

}  // namespace CloudFolders
