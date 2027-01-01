#pragma once

#include <optional>

#include <QByteArray>
#include <QCryptographicHash>
#include <QHash>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVector>
#include <utility>

#include "BaseInstance.h"
#include "InstanceTask.h"
#include "minecraft/ModLoaderType.h"
#include "net/ContentCache.h"

class Resource;

class ModrinthCreationTask final : public InstanceTask {
    Q_OBJECT
    struct File {
        QString path;

        QCryptographicHash::Algorithm hashAlgorithm;
        QByteArray hash;
        QQueue<QUrl> downloads;
        bool required = true;
        // Where it goes, once the path has been checked.
        QString target;
    };

   public:
    ModrinthCreationTask(const QString& stagingPath,
                         bool trustedSource,
                         SettingsObject* globalSettings,
                         QWidget* parent,
                         QString id,
                         QString versionId = {},
                         QString originalInstanceId = {});
    ~ModrinthCreationTask() override;

    bool abort() override;
    // Where the pack is from when that is not the site its format belongs to, "github".
    void setPackSite(const QString& site) { m_packSite = site; }

    void createInstance();
    void executeTask() override;

   private slots:
    void finishInstall();

   private:
    bool parseManifest(const QString&, std::vector<File>&, bool setInternalData = true, bool showOptionalDialog = true);

    // A mod the player switched on or off in the old version arrives like that in the new one, whatever it is called there.
    // One the player put another version of in its place is not under the name the pack gave it: that one goes as well.
    // `staying` are the projects of which the new version has the same file.
    void carrySwitches(const std::vector<File>& oldFiles, const QSet<QString>& staying, const QDir& oldGame);
    void downloadMissing(const QList<ContentCache::Wanted>& known, const QSet<QString>& taken, const QString& preferredLoader);
    void ensureMetaLoop();
    void setManagedPack(BaseInstance* instance);

    [[nodiscard]] bool promptForUntrustedMods();
    // The mods inside the pack itself, by their path in the game folder.
    [[nodiscard]] QStringList modsInPack() const;
    [[nodiscard]] bool promptForPlaces();

   private:
    QWidget* m_parent = nullptr;
    bool m_trustedSource;
    QString m_packSite;

    QString m_minecraftVersion;
    QList<std::pair<ModLoaderType, QString>> m_loaderVersions;
    QString m_managedId, m_managedVersionId, m_managedName;

    std::vector<File> m_files;
    // The index of the new version has been read. With nothing in `m_files` the update brings no new file.
    bool m_indexRead = false;
    Task::Ptr m_task;

    std::unique_ptr<MinecraftInstance> m_newInstance;

    QString m_rootPath = "minecraft";

    QHash<QString, Resource*> m_resources;

    // Files on their way out of the shared store or into it.
    Task::Ptr m_store;
};
