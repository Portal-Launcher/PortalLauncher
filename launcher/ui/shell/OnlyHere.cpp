// SPDX-License-Identifier: GPL-3.0-only
#include "OnlyHere.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStorageInfo>
#include <QtConcurrent>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "PackShelf.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/World.h"
#include "portalaccount/Keeper.h"
#include "portalaccount/Service.h"

namespace Portal {

namespace {

QString keyOf(const QString& worldDir)
{
    const QString path = QDir::cleanPath(QFileInfo(worldDir).absoluteFilePath());
#ifdef Q_OS_WIN
    return path.toLower();
#else
    return path;
#endif
}

struct Saves {
    QString id;
    QString name;
    QString dir;
    // Folders in there whose world others have too.
    QSet<QString> shared;
};

struct Found {
    QString id;
    QString instance;
    QString folder;
    QString name;
    qint64 played = 0;
    QString key;
};

}  // namespace

OnlyHere* OnlyHere::get()
{
    static OnlyHere* one = new OnlyHere(APPLICATION);
    return one;
}

OnlyHere::OnlyHere(QObject* parent) : QObject(parent), m_file(FS::PathCombine(APPLICATION->dataRoot(), "portal-world-copies.json"))
{
    if (const auto data = m_file.read(); data && !takeIn(*data))
        m_file.damaged();
}

bool OnlyHere::takeIn(const QByteArray& data)
{
    const QJsonObject root = QJsonDocument::fromJson(data).object();
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version < 1)
        return false;
    m_newer = version > FormatVersion;
    const QJsonObject copies = root.value(QStringLiteral("copies")).toObject();
    for (auto it = copies.begin(); it != copies.end(); ++it) {
        if (!m_copies.contains(it.key()))
            m_copies.insert(it.key(), it.value());
    }
    return true;
}

void OnlyHere::save()
{
    const bool may = m_file.ready([this](const QByteArray& data) {
        if (!takeIn(data))
            m_file.damaged();
        return true;
    });
    if (!may || m_newer)
        return;
    const QJsonObject root{ { QStringLiteral("version"), FormatVersion }, { QStringLiteral("copies"), m_copies } };
    if (const QString why = m_file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)); !why.isEmpty())
        qWarning() << "The list of world copies was not saved:" << why;
}

bool OnlyHere::elsewhere(const QString& file, const QString& place)
{
    const QString folder = QFileInfo(file).absolutePath();
    const QStorageInfo there(folder);
    const QStorageInfo here(QFileInfo(place).absolutePath());
    if (there.isValid() && here.isValid() && there.rootPath() != here.rootPath())
        return true;
    // A world that lies in such a folder itself is no better off for a second copy beside it.
    static const QStringList kept{ QStringLiteral("onedrive"), QStringLiteral("dropbox"), QStringLiteral("google drive"), QStringLiteral("my drive"),
                                   QStringLiteral("icloud drive"), QStringLiteral("iclouddrive"), QStringLiteral("nextcloud"), QStringLiteral("pcloud drive") };
    const auto inOne = [](const QString& path) {
        const QStringList parts = QDir::fromNativeSeparators(path).toLower().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return std::any_of(parts.cbegin(), parts.cend(), [](const QString& part) {
            return std::any_of(kept.cbegin(), kept.cend(), [&part](const QString& one) { return part == one || part.startsWith(one + QLatin1String(" - ")); });
        });
    };
    return inOne(folder) && !inOne(QFileInfo(place).absolutePath());
}

void OnlyHere::copied(const QString& worldDir, const QString& file)
{
    if (!elsewhere(file, worldDir))
        return;
    m_copies.insert(keyOf(worldDir), QJsonObject{ { QStringLiteral("file"), QDir::toNativeSeparators(file) }, { QStringLiteral("at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()) } });
    save();
    if (!m_state.isEmpty())
        look();
}

void OnlyHere::look()
{
    if (m_state == QLatin1String("looking") || !APPLICATION->instances())
        return;
    m_state = QStringLiteral("looking");
    emit changed();

    QStringList files;
    const QJsonObject packs = PackShelf::all();
    const QJsonObject here = PackShelf::here();
    for (auto it = here.begin(); it != here.end(); ++it) {
        if (!APPLICATION->instances()->getInstanceById(it.value().toString()))
            continue;
        for (const QJsonValue& one : packs.value(it.key()).toObject().value(QStringLiteral("left")).toArray()) {
            if (!files.contains(one.toString()))
                files.append(one.toString());
        }
    }
    files.sort(Qt::CaseInsensitive);

    QHash<QString, QSet<QString>> shared;
    if (PortalAccount::Service::available()) {
        const QString me = PortalAccount::Service::get()->id();
        for (const PortalAccount::Keeper::Shown& one : PortalAccount::Keeper::get()->worlds()) {
            const bool carried = std::any_of(one.world.people.cbegin(), one.world.people.cend(), [&me](const auto& person) { return person.id != me && person.carries && person.agreed; });
            if ((one.shelved || carried) && !one.folder.isEmpty())
                shared[one.instanceId].insert(one.folder);
        }
    }
    QList<Saves> saves;
    for (int i = 0; i < APPLICATION->instances()->count(); ++i) {
        MinecraftInstance* one = APPLICATION->instances()->at(i);
        saves.append({ one->id(), one->name(), one->worldDir(), shared.value(one->id()) });
    }
    auto* watcher = new QFutureWatcher<QList<Found>>(this);
    connect(watcher, &QFutureWatcher<QList<Found>>::finished, this, [this, watcher, files] {
        watcher->deleteLater();
        QVariantList out;
        for (const Found& one : watcher->result()) {
            const double copied = m_copies.value(one.key).toObject().value(QStringLiteral("at")).toDouble();
            if (copied >= static_cast<double>(one.played))
                continue;
            out.append(QVariantMap{ { "instanceId", one.id }, { "instance", one.instance }, { "folder", one.folder }, { "name", one.name }, { "played", static_cast<double>(one.played) }, { "copied", copied } });
        }
        m_worlds = out;
        m_files = files;
        m_state = QStringLiteral("known");
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run([saves] {
        QList<Found> out;
        QSet<QString> seen;
        for (const Saves& one : saves) {
            const QFileInfoList folders = QDir(one.dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo& folder : folders) {
                const QFileInfo level(QDir(folder.absoluteFilePath()).filePath(QStringLiteral("level.dat")));
                const QString key = keyOf(folder.canonicalFilePath());
                // Instances may share one saves folder.
                if (!level.exists() || one.shared.contains(folder.fileName()) || seen.contains(key))
                    continue;
                seen.insert(key);
                World world(folder);
                world.loadMetadata();
                const QString name = world.name();
                out.append({ one.id, one.name, folder.fileName(), name.isEmpty() ? folder.fileName() : name, level.lastModified().toMSecsSinceEpoch(), keyOf(folder.absoluteFilePath()) });
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.played > b.played; });
        return out;
    }));
}

}  // namespace Portal
