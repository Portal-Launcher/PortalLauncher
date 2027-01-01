#include "ModrinthInstanceCreationTask.h"

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "Json.h"

#include "QObjectPtr.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/PlayersFiles.h"

#include "minecraft/mod/Mod.h"
#include "modplatform/EnsureMetadataTask.h"
#include "modplatform/helpers/OverrideUtils.h"

#include "net/ChecksumValidator.h"
#include "net/ContentCache.h"

#include "net/ApiRequest.h"
#include "net/NetJob.h"
#include "packsource/GitHubPacks.h"

#include "modplatform/ModIndex.h"
#include "settings/INISettingsObject.h"

#include "discover/DiscoverPrompts.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/UntrustedModsDialog.h"
#include "ui/pages/modplatform/OptionalModDialog.h"

#include <QAbstractButton>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <algorithm>
#include <iterator>
#include <vector>


namespace {
/** The pool keys files by the same hash the pack format gave us. */
QString contentPoolHashType(QCryptographicHash::Algorithm algorithm)
{
    switch (algorithm) {
        case QCryptographicHash::Sha512:
            return QStringLiteral("sha512");
        case QCryptographicHash::Sha256:
            return QStringLiteral("sha256");
        case QCryptographicHash::Sha1:
            return QStringLiteral("sha1");
        case QCryptographicHash::Md5:
            return QStringLiteral("md5");
        default:
            return {};
    }
}

// cdn.modrinth.com/data/<project>/versions/<version>/<file>
QString projectOf(const QQueue<QUrl>& downloads)
{
    for (const QUrl& url : downloads) {
        const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 4 && parts.at(0) == QLatin1String("data"))
            return parts.at(1);
    }
    return {};
}
}  // namespace
bool ModrinthCreationTask::abort()
{
    if (!canAbort()) {
        return false;
    }

    // This one ends when it has put down the file it has in hand, and only then may the folder go.
    if (m_store && m_store->isRunning()) {
        return m_store->abort();
    }
    if (m_task) {
        m_task->abort();
    }
    return InstanceTask::abort();
}

void ModrinthCreationTask::executeTask()
{
    auto* instanceList = APPLICATION->instances();

    // FIXME: How to handle situations when there's more than one install already for a given modpack?
    // Questions are asked below, and the instance can be deleted before they are answered.
    QPointer<BaseInstance> inst;
    if (auto originalId = originalInstanceID(); !originalId.isEmpty()) {
        inst = instanceList->getInstanceById(originalId);
        if (!inst) {
            emitFailed(tr("The instance was removed while its update was being prepared."));
            return;
        }
    } else {
        inst = instanceList->getInstanceByManagedName(originalName());

        if (!inst) {
            inst = instanceList->getInstanceById(originalName());

            if (!inst) {
                createInstance();
                return;
            }
        }
    }

    QString indexPath = FS::PathCombine(m_stagingPath, "modrinth.index.json");
    if (!parseManifest(indexPath, m_files, true, false)) {
        return;
    }
    m_indexRead = true;

    auto versionName = inst->getManagedPackVersionName();
    m_rootPath = QFileInfo(inst->gameRoot()).fileName();
    auto versionStr = !versionName.isEmpty() ? tr(" (version %1)").arg(versionName) : "";

    if (shouldConfirmUpdate()) {
        auto shouldUpdate = askIfShouldUpdate(m_parent, versionStr);
        if (shouldUpdate == ShouldUpdate::SkipUpdating) {
            createInstance();
            return;
        }
        if (shouldUpdate == ShouldUpdate::Cancel) {
            emitAborted();
            return;
        }
        if (!inst) {
            emitFailed(tr("The instance was removed while its update was being prepared."));
            return;
        }
    }

    // Remove repeated files, we don't need to download them!
    QDir oldInstDir(inst->instanceRoot());

    QString oldIndexFolder(FS::PathCombine(oldInstDir.absolutePath(), "mrpack"));

    QString oldIndexPath(FS::PathCombine(oldIndexFolder, "modrinth.index.json"));
    QFileInfo oldIndexFile(oldIndexPath);
    if (oldIndexFile.exists()) {
        std::vector<File> oldFiles;
        parseManifest(oldIndexPath, oldFiles, false, false);

        QSet<QString> staying;
        // Let's remove all duplicated, identical resources!
        for (auto filesIterator = m_files.begin(); filesIterator != m_files.end();) {
            const auto& file = *filesIterator;
            bool erased = false;

            for (auto oldFilesIterator = oldFiles.begin(); oldFilesIterator != oldFiles.end();) {
                const auto& oldFile = *oldFilesIterator;

                if (oldFile.hash == file.hash) {
                    qDebug() << "Removed file at" << file.path << "from list of downloads";
                    staying.insert(projectOf(oldFile.downloads));
                    filesIterator = m_files.erase(filesIterator);
                    oldFilesIterator = oldFiles.erase(oldFilesIterator);
                    erased = true;
                    break;
                }

                ++oldFilesIterator;
            }

            if (!erased) {
                ++filesIterator;
            }
        }

        QDir oldMinecraftDir(inst->gameRoot());

        // Some files were removed from the old version, and some will be downloaded in an updated version,
        // so we're fine removing them!
        if (!oldFiles.empty()) {
            carrySwitches(oldFiles, staying, oldMinecraftDir);
            for (const auto& file : oldFiles) {
                scheduleToDelete(m_parent, oldMinecraftDir, file.path, true);
            }
        }

        // We will remove all the previous overrides, to prevent duplicate files! What the player changed in them is looked
        // after when the update goes in, see PlayersFiles.
        auto oldOverrides = Override::readOverrides("overrides", oldIndexFolder);
        for (const auto& entry : oldOverrides) {
            scheduleToDelete(m_parent, oldMinecraftDir, entry);
        }

        auto oldClientOverrides = Override::readOverrides("client-overrides", oldIndexFolder);
        for (const auto& entry : oldClientOverrides) {
            scheduleToDelete(m_parent, oldMinecraftDir, entry);
        }
    } else {
        // We don't have an old index file, so we may duplicate stuff!
        auto* dialog = CustomMessageBox::selectable(m_parent, tr("No index file."),
                                                    tr("We couldn't find a suitable index file for the older version. This may cause some "
                                                       "of the files to be duplicated. Do you want to continue?"),
                                                    QMessageBox::Warning, QMessageBox::Ok | QMessageBox::Cancel);

        auto* prompts = Discovery::Prompts::active();
        if (prompts ? !prompts->carryOn(dialog->windowTitle(), dialog->text()) : dialog->exec() == QDialog::DialogCode::Rejected) {
            emitAborted();
            return;
        }
    }

    if (!inst) {
        emitFailed(tr("The instance was removed while its update was being prepared."));
        return;
    }
    setOverride(true, inst->id());
    qDebug() << "Will override instance!";

    // We let it go through the createInstance() stage, just with a couple modifications for updating
    createInstance();
}

void ModrinthCreationTask::carrySwitches(const std::vector<File>& oldFiles, const QSet<QString>& staying, const QDir& oldGame)
{
    const auto off = QStringLiteral(".disabled");
    const auto nameOf = [&off](const QString& path) { return path.endsWith(off) ? path.chopped(off.size()) : path; };

    QStringList folders;
    for (const File& file : oldFiles) {
        if (const QString folder = QFileInfo(file.path).path(); !folders.contains(folder))
            folders.append(folder);
    }
    const auto notes = Override::notedFiles(oldGame, folders, ModPlatform::ResourceProvider::MODRINTH);
    QSet<QString> coming;
    for (const File& file : m_files)
        coming.insert(projectOf(file.downloads));

    QHash<QString, bool> switchedOn;
    for (const File& file : oldFiles) {
        const QString project = projectOf(file.downloads);
        if (project.isEmpty())
            continue;
        auto noted = notes.value(project);
        // Nothing comes in its place, so there is nothing to have twice: what the player put there stays.
        if (staying.contains(project) || !coming.contains(project))
            noted = Override::NotedFile();
        const auto old = Override::findOldFile(oldGame, { nameOf(file.path) }, noted);
        for (const QString& path : old.paths)
            scheduleToDelete(m_parent, oldGame, path, true);
        if (old.on)
            switchedOn.insert(project, *old.on);
    }
    for (File& file : m_files) {
        const auto was = switchedOn.constFind(projectOf(file.downloads));
        if (was != switchedOn.constEnd())
            file.path = *was ? nameOf(file.path) : nameOf(file.path) + off;
    }
}

// https://docs.modrinth.com/docs/modpacks/format_definition/
void ModrinthCreationTask::createInstance()
{
    QString parentFolder(FS::PathCombine(m_stagingPath, "mrpack"));

    QString indexPath = FS::PathCombine(m_stagingPath, "modrinth.index.json");
    if (!m_indexRead && !parseManifest(indexPath, m_files, true, true)) {
        return;
    }

    // Keep index file in case we need it some other time (like when changing versions)
    QString newIndexPlace(FS::PathCombine(parentFolder, "modrinth.index.json"));
    FS::ensureFilePathExists(newIndexPlace);
    FS::move(indexPath, newIndexPlace);

    auto mcPath = FS::PathCombine(m_stagingPath, m_rootPath);

    auto overridePath = FS::PathCombine(m_stagingPath, "overrides");
    if (QFile::exists(overridePath)) {
        // Create a list of overrides in "overrides.txt" inside mrpack/
        Override::createOverrides("overrides", parentFolder, overridePath);

        // Apply the overrides
        if (!FS::move(overridePath, mcPath)) {
            emitFailed(tr("Could not rename the overrides folder:\n") + "overrides");
            return;
        }
    }

    // Do client overrides
    auto clientOverridePath = FS::PathCombine(m_stagingPath, "client-overrides");
    if (QFile::exists(clientOverridePath)) {
        // Create a list of overrides in "client-overrides.txt" inside mrpack/
        Override::createOverrides("client-overrides", parentFolder, clientOverridePath);

        // Apply the overrides
        if (!FS::overrideFolder(mcPath, clientOverridePath)) {
            emitFailed(tr("Could not rename the client overrides folder:\n") + "client overrides");
            return;
        }
    }

    PlayersFiles::record(m_stagingPath, m_rootPath);

    if (m_packSite == GitHubPacks::kType) {
        const auto index = FS::read(newIndexPlace);
        if (const auto places = GitHubPacks::placesOf(index.value_or(QByteArray())); !places.unsafe.isEmpty()) {
            emitFailed(tr("This pack downloads %1 over a connection that isn't encrypted, so it was not installed.").arg(places.unsafe.first()));
            return;
        }
    }
    if (!(m_packSite == GitHubPacks::kType ? promptForPlaces() : promptForUntrustedMods())) {
        emitAborted();
        return;
    }

    QString configPath = FS::PathCombine(m_stagingPath, "instance.cfg");
    auto instanceSettings = std::make_unique<INISettingsObject>(configPath);
    m_newInstance = std::make_unique<MinecraftInstance>(m_globalSettings, std::move(instanceSettings), m_stagingPath);

    auto* components = m_newInstance->getPackProfile();
    components->buildingFromScratch();
    components->setComponentVersion("net.minecraft", m_minecraftVersion, true);

    QString preferredLoader;
    for (const auto& [loader, version] : m_loaderVersions) {
        const auto componentId = loader.componentId();
        if (!componentId.has_value()) {
            logWarning(tr("Cannot install unsupported loader: %1").arg(loader.displayName()));
            continue;
        }

        components->setComponentVersion(componentId.value(), version);
        preferredLoader = loader.toString();
    }

    if (m_instIcon != "default") {
        m_newInstance->setIconKey(m_instIcon);
    } else if (!m_managedId.isEmpty() && m_packSite.isEmpty()) {
        m_newInstance->setIconKey("modrinth");
    }

    setManagedPack(m_newInstance.get());

    m_newInstance->setName(name());
    m_newInstance->saveNow();

    auto rootModpackPath = FS::PathCombine(m_stagingPath, m_rootPath);
    auto rootModpackUrl = QUrl::fromLocalFile(rootModpackPath);
    QList<ContentCache::Wanted> known;
    // TODO make this work with other sorts of resource
    for (auto& file : m_files) {
        auto fileName = file.path;
        fileName = FS::RemoveInvalidPathChars(fileName);
        auto filePath = FS::PathCombine(rootModpackPath, fileName);
        if (!rootModpackUrl.isParentOf(QUrl::fromLocalFile(filePath))) {
            // This means we somehow got out of the root folder, so abort here to prevent exploits
            emitFailed(
                tr("One of the files has a path that leads to an arbitrary location (%1). This is a security risk and isn't allowed.")
                    .arg(fileName));
            return;
        }
        if (fileName.startsWith("mods/")) {
            auto* mod = new Mod(filePath);
            ModDetails d;
            d.mod_id = filePath;
            mod->setDetails(d);
            m_resources.insert(file.hash.toHex(), mod);
        }
        if (file.downloads.empty()) {
            emitFailed(tr("The file '%1' is missing a download link. This is invalid in the pack format.").arg(fileName));
            return;
        }
        file.target = filePath;
        if (const QString hashType = contentPoolHashType(file.hashAlgorithm); !hashType.isEmpty()) {
            known.append({ .path = filePath, .hashType = hashType, .hash = QString::fromLatin1(file.hash.toHex()) });
        }
    }

    setStatus(tr("Downloading mods..."));
    setAbortable(true);
    // Another instance may already have some of these exact files: they are linked from the
    // content pool instead of downloaded again.
    auto take = makeShared<ContentCache::TakeTask>(known);
    connect(take.get(), &Task::succeeded, this, [this, known, preferredLoader, take = take.get()] {
        const QSet<QString> taken = take->taken();
        qDebug() << "Served" << taken.size() << "of" << m_files.size() << "files from the content pool";
        downloadMissing(known, taken, preferredLoader);
    });
    connect(take.get(), &Task::aborted, this, &ModrinthCreationTask::emitAborted);
    m_store = take;
    take->start();
}

void ModrinthCreationTask::downloadMissing(const QList<ContentCache::Wanted>& known, const QSet<QString>& taken, const QString& preferredLoader)
{
    auto downloadMods = makeShared<NetJob>(tr("Mod Download Modrinth"), APPLICATION->network());
    for (auto& file : m_files) {
        const QString filePath = file.target;
        if (taken.contains(filePath)) {
            continue;
        }
        qDebug() << "Will try to download" << file.downloads.front() << "to" << filePath;

        Net::ModrinthDownloadMeta meta{ .reason = shouldOverride() ? "update" : "modpack",
                                        .gameVersion = m_minecraftVersion,
                                        .loader = preferredLoader,
                                        .dependentOn = !m_managedId.isEmpty() ? m_managedVersionId : "" };

        QUrl downloadUrl = file.downloads.dequeue();
        auto dl = Net::ApiRequest::makeFile(downloadUrl, filePath, Net::Request::Option::NoOptions, meta);
        dl->addValidator(new Net::ChecksumValidator(file.hashAlgorithm, file.hash));
        downloadMods->addNetAction(dl);
        if (!file.downloads.empty()) {
            // FIXME: This really needs to be put into a ConcurrentTask of
            // MultipleOptionsTask's , once those exist :)
            auto param = dl.toWeakRef();
            connect(dl.get(), &Task::failed, dl.get(), [&file, filePath, param, downloadMods, meta] {
                QUrl fallbackUrl = file.downloads.dequeue();
                auto ndl = Net::ApiRequest::makeFile(fallbackUrl, filePath, Net::Request::Option::NoOptions, meta);
                ndl->addValidator(new Net::ChecksumValidator(file.hashAlgorithm, file.hash));
                downloadMods->addNetAction(ndl);
                if (auto shared = param.lock()) {
                    shared->succeeded();
                }
            });
        }
    }

    connect(downloadMods.get(), &NetJob::succeeded, this, [this, known, taken] {
        // Everything that was downloaded is hash-verified; remember it for the
        // next instance that wants the same file.
        QList<ContentCache::Wanted> fresh;
        std::ranges::copy_if(known, std::back_inserter(fresh), [&taken](const auto& file) { return !taken.contains(file.path); });
        auto keep = makeShared<ContentCache::KeepTask>(fresh);
        connect(keep.get(), &Task::succeeded, this, &ModrinthCreationTask::ensureMetaLoop);
        connect(keep.get(), &Task::aborted, this, &ModrinthCreationTask::emitAborted);
        m_store = keep;
        keep->start();
    });
    connect(downloadMods.get(), &NetJob::failed, this, &ModrinthCreationTask::emitFailed);
    connect(downloadMods.get(), &NetJob::aborted, this, &ModrinthCreationTask::emitAborted);
    connect(downloadMods.get(), &NetJob::progress, this, [this](qint64 current, qint64 total) {
        setDetails(tr("%1 out of %2 complete").arg(current).arg(total));
        setProgress(current, total);
    });
    connect(downloadMods.get(), &NetJob::stepProgress, this, &ModrinthCreationTask::propagateStepProgress);

    m_task = downloadMods;
    downloadMods->start();
}

bool ModrinthCreationTask::parseManifest(const QString& indexPath, std::vector<File>& files, bool setInternalData, bool showOptionalDialog)
{
    std::vector<File> optionalFiles;
    auto parse = [this, &indexPath, &setInternalData, &files, &optionalFiles] -> Result<> {
        TRY_INTO(const auto& obj, Json::requireObject(indexPath, "modrinth.index.json"))
        TRY_INTO(const auto& formatVersion, Json::requireInteger(obj, "formatVersion", "modrinth.index.json"))
        if (formatVersion != 1) {
            return std::unexpected(QString("Unknown format version: %1").arg(formatVersion));
        }
        TRY_INTO(const auto& game, Json::requireString(obj, "game", "modrinth.index.json"))
        if (game != "minecraft") {
            return std::unexpected("Unknown game: " + game);
        }

        if (setInternalData) {
            if (m_managedVersionId.isEmpty()) {
                m_managedVersionId = obj.value("versionId").toString();
            }
            m_managedName = obj.value("name").toString();
        }

        TRY_INTO(const auto& jsonFiles, Json::requireIsArrayOf<QJsonObject>(obj, "files", "modrinth.index.json"))
        for (const auto& modInfo : jsonFiles) {
            File file;
            TRY_INTO(auto path, Json::requireString(modInfo, "path"))
            file.path = path.replace("\\", "/");

            auto env = modInfo["env"].toObject();
            // 'env' field is optional
            if (!env.isEmpty()) {
                QString support = env["client"].toString("unsupported");
                if (support == "unsupported") {
                    continue;
                }
                if (support == "optional") {
                    file.required = false;
                }
            }

            TRY_INTO(file.hash, Json::requireObject(modInfo, "hashes")
                                    .and_then([](const auto& v) { return Json::requireString(v, "sha512"); })
                                    .and_then([](const auto& v) -> Result<QByteArray> { return QByteArray::fromHex(v.toLatin1()); }))
            file.hashAlgorithm = QCryptographicHash::Sha512;

            // Do not use requireUrl, which uses StrictMode, instead use QUrl's default TolerantMode
            // (as Modrinth seems to incorrectly handle spaces)

            auto downloadArr = modInfo["downloads"].toArray();
            for (auto download : downloadArr) {
                qWarning() << download.toString();
                bool isLast = download.toString() == downloadArr.last().toString();

                auto downloadUrl = QUrl(download.toString());

                if (!downloadUrl.isValid()) {
                    qDebug() << QString("Download URL (%1) for %2 is not a correctly formatted URL").arg(downloadUrl.toString(), file.path);
                    if (isLast && file.downloads.isEmpty()) {
                        return std::unexpected(tr("Download URL for %1 is not a correctly formatted URL").arg(file.path));
                    }
                } else {
                    file.downloads.push_back(downloadUrl);
                }
            }

            (file.required ? files : optionalFiles).push_back(file);
        }

        if (setInternalData) {
            TRY_INTO(const auto& dependencies, Json::requireObject(obj, "dependencies", "modrinth.index.json"))
            for (auto it = dependencies.begin(), end = dependencies.end(); it != end; ++it) {
                QString name = it.key();

                if (name == "minecraft") {
                    TRY_INTO(m_minecraftVersion, Json::requireString(*it, "Minecraft version"))
                    continue;
                }

                // NOTE: for some reason Modrinth sometimes uses a loader suffix unlike with filters
                // hell yeah let's just indiscriminately remove this prefix
                const QString optionalSuffix = "-loader";
                if (name.endsWith(optionalSuffix)) {
                    name.chop(optionalSuffix.size());
                }
                const auto modLoader = ModLoaderType::fromString(name);
                if (!modLoader.isValid()) {
                    return std::unexpected(tr("Dependency '%1' is not recognized").arg(it.key()));
                }

                TRY_INTO(const auto& loaderVersion, Json::requireString(*it, modLoader.displayName() + " version"));
                m_loaderVersions.append({ modLoader, loaderVersion });
            }
        }
        return {};
    };
    if (auto res = parse(); !res) {
        emitFailed(tr("Could not understand pack index:\n") + res.error());
        return false;
    }
    if (!optionalFiles.empty()) {
        if (showOptionalDialog) {
            QStringList oFiles;
            for (const auto& file : optionalFiles) {
                oFiles.push_back(file.path);
            }
            QStringList selectedMods;
            if (auto* prompts = Discovery::Prompts::active()) {
                if (!prompts->chooseOptional(oFiles, &selectedMods)) {
                    emitAborted();
                    return false;
                }
            } else {
                OptionalModDialog optionalModDialog(m_parent, oFiles);
                if (optionalModDialog.exec() == QDialog::Rejected) {
                    emitAborted();
                    return false;
                }
                selectedMods = optionalModDialog.getResult();
            }
            for (auto file : optionalFiles) {
                if (selectedMods.contains(file.path)) {
                    file.required = true;
                } else {
                    file.path += ".disabled";
                }
                files.push_back(file);
            }
        } else {
            for (auto file : optionalFiles) {
                file.path += ".disabled";
                files.push_back(file);
            }
        }
    }

    return true;
}

void ModrinthCreationTask::ensureMetaLoop()
{
    const QDir folder = FS::PathCombine(m_newInstance->modsRoot(), ".index");
    auto ensureMetadataTask = makeShared<EnsureMetadataTask>(m_resources, folder, ModPlatform::ResourceProvider::MODRINTH);
    ensureMetadataTask->setUpdateLock(true);
    connect(ensureMetadataTask.get(), &Task::succeeded, this, &ModrinthCreationTask::finishInstall);
    connect(ensureMetadataTask.get(), &Task::failed, this, &ModrinthCreationTask::emitFailed);
    connect(ensureMetadataTask.get(), &Task::aborted, this, &ModrinthCreationTask::emitAborted);
    connect(ensureMetadataTask.get(), &Task::progress, this, [this](qint64 current, qint64 total) {
        setDetails(tr("%1 out of %2 complete").arg(current).arg(total));
        setProgress(current, total);
    });
    connect(ensureMetadataTask.get(), &Task::stepProgress, this, &ModrinthCreationTask::propagateStepProgress);

    ensureMetadataTask->start();
    m_task = ensureMetadataTask;
}

QStringList ModrinthCreationTask::modsInPack() const
{
    QStringList mods;
    const QDir mcDir{ FS::PathCombine(m_stagingPath, m_rootPath) };
    const QString modsPath{ FS::PathCombine(m_stagingPath, m_rootPath, "mods") };
    if (QDir(modsPath).exists()) {
        for (const auto& entry :
             QDirListing(modsPath, QDirListing::IteratorFlag::FilesOnly | QDirListing::IteratorFlag::ResolveSymlinks |
                                       QDirListing::IteratorFlag::FollowDirSymlinks | QDirListing::IteratorFlag::Recursive)) {
            mods.append(mcDir.relativeFilePath(entry.absoluteFilePath()));
        }
    }
    return mods;
}

// Nobody has looked at a pack from GitHub, and it can send Portal anywhere. Asked before the first of its downloads.
bool ModrinthCreationTask::promptForPlaces()
{
    GitHubPacks::Places before;
    bool hadMods = false;
    if (const BaseInstance* inst = shouldOverride() ? instanceToOverride() : nullptr) {
        const QString record = FS::PathCombine(inst->instanceRoot(), "mrpack");
        before = GitHubPacks::placesOf(FS::read(FS::PathCombine(record, "modrinth.index.json")).value_or(QByteArray()));
        const QStringList old = Override::readOverrides("overrides", record) + Override::readOverrides("client-overrides", record);
        hadMods = std::any_of(old.cbegin(), old.cend(), [](const QString& path) { return path.startsWith("mods/"); });
    }
    const auto index = FS::read(FS::PathCombine(m_stagingPath, "mrpack", "modrinth.index.json"));
    const auto question = GitHubPacks::questionFor(GitHubPacks::placesOf(index.value_or(QByteArray())), modsInPack(), before, hadMods);
    if (question.nothing())
        return true;
    if (auto* prompts = Discovery::Prompts::active())
        return prompts->trustPlaces(question.places, question.files);
    UntrustedModsDialog dialog{ question.places + question.files, m_parent };
    return dialog.exec() == QDialog::Accepted;
}

bool ModrinthCreationTask::promptForUntrustedMods()
{
    if (m_trustedSource) {
        return true;
    }

    QStringList untrustedMods;

    for (const auto& file : m_files) {
        for (const auto& url : file.downloads) {
            if (url.scheme() != "https" || url.host() != BuildConfig.MODRINTH_DOWNLOAD_HOST) {
                untrustedMods.append(file.path);
                break;
            }
        }
    }

    untrustedMods += modsInPack();

    if (untrustedMods.empty()) {
        return true;
    }

    // A pack the new window installs asks there, not in a dialog of its own.
    if (auto* prompts = Discovery::Prompts::active()) {
        return prompts->trustFiles(untrustedMods);
    }

    UntrustedModsDialog dialog{ untrustedMods, m_parent };
    return dialog.exec() == QDialog::Accepted;
}

ModrinthCreationTask::ModrinthCreationTask(const QString& stagingPath,
                                           bool trustedSource,
                                           SettingsObject* globalSettings,
                                           QWidget* parent,
                                           QString id,
                                           QString versionId,
                                           QString originalInstanceId)
    : m_parent(parent), m_trustedSource(trustedSource), m_managedId(std::move(id)), m_managedVersionId(std::move(versionId))
{
    setStagingPath(stagingPath);
    setParentSettings(globalSettings);

    m_originalInstanceId = std::move(originalInstanceId);
}

ModrinthCreationTask::~ModrinthCreationTask()
{
    for (auto* resource : m_resources) {
        delete resource;
    }
    m_resources.clear();
}

void ModrinthCreationTask::setManagedPack(BaseInstance* instance)
{
    // Don't add managed info to packs without an ID (most likely imported from ZIP)
    if (!m_managedId.isEmpty()) {
        instance->setManagedPack(m_packSite.isEmpty() ? QStringLiteral("modrinth") : m_packSite, m_managedId, m_managedName, m_managedVersionId, version());
    } else {
        instance->setManagedPack("modrinth", "", name(), "", "");
    }
}

void ModrinthCreationTask::finishInstall()
{
    // Nothing of the installed instance is touched here. What it takes over is only noted; it goes in with the files.
    if (shouldOverride()) {
        auto* inst = instanceToOverride();
        if (!inst) {
            emitFailed(tr("The instance was removed while its update was being prepared."));
            return;
        }

        // Only change the name if it didn't use a custom name, so that the previous custom name
        // is preserved, but if we're using the original one, we update the version string.
        QString newName;
        if (inst->name().contains(inst->getManagedPackVersionName()) && inst->name() != name() &&
            askForChangingInstanceName(m_parent, inst->name(), name()) == InstanceNameChange::ShouldChange) {
            newName = name();
        }
        // It may be gone by the time the question is answered.
        inst = instanceToOverride();
        if (!inst) {
            emitFailed(tr("The instance was removed while its update was being prepared."));
            return;
        }
        setAfterUpdate(inst, m_newInstance.get(), newName);
    }
    downloadFiles(m_newInstance.get());
}
