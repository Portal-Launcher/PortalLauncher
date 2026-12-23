// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023 Trial97 <alexandru.tripon97@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QAbstractListModel>
#include <QDir>
#include <QFileSystemWatcher>
#include <QTimer>

#include "KeptFile.h"
#include "QObjectPtr.h"
#include "SkinModel.h"
#include "minecraft/auth/MinecraftAccount.h"

class SkinList : public QAbstractListModel {
    Q_OBJECT
   public:
    explicit SkinList(QObject* parent, QString path, MinecraftAccountPtr acct);
    ~SkinList() override;

    // Reading the folder decodes every picture in it, which with a couple of hundred skins
    // is too long to hold a window up for. These let it be done somewhere else:
    // readFolder() only touches files and may run on any thread, and a list made with
    // Deferred reads nothing until adopt() hands it what readFolder() found.
    struct AccountSkin {
        QString profileName;
        QString url;
        QByteArray data;
        QString variant;
        QString cape;
    };
    struct Listing {
        QList<SkinModel> skins;
        bool needsSave = false;
        // How reading index.json went, and what it says about skins whose picture would not open just now.
        KeptFile::State index = KeptFile::State::Missing;
        bool damaged = false;
        QList<QJsonObject> unopened;
    };
    struct Deferred {};
    SkinList(QObject* parent, MinecraftAccountPtr acct, Deferred);
    static AccountSkin accountSkinOf(const MinecraftAccountPtr& acct);
    // `before` is what was read last time: a picture that has not changed since is not read again, and what it says
    // stands in for an index that cannot be read, or that `behind` says has not been brought up to date yet.
    static Listing readFolder(const QString& path, const AccountSkin& account, const QList<SkinModel>& before = {}, bool behind = false);
    void adopt(const QString& path, const Listing& listing);
    bool isAdopted() const { return m_adopted; }
    QList<SkinModel> skins() const { return m_skinList; }

    int getSkinIndex(const QString& key) const;

    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& idx, const QVariant& value, int role) override;
    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;

    virtual QStringList mimeTypes() const override;
    virtual Qt::DropActions supportedDropActions() const override;
    virtual bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;

    bool deleteSkin(const QString& key, bool trash);

    void installSkins(const QStringList& iconFiles);
    QString installSkin(const QString& file, const QString& name = {});

    const SkinModel* skin(const QString& key) const;
    SkinModel* skin(const QString& key);

    void startWatching();
    void stopWatching();

    QString getDir() const { return m_dir.absolutePath(); }
    void save();
    int getSelectedAccountSkin();

    void updateSkin(SkinModel* s);
    // While many change at once the index waits, and is written once when this is let go.
    void holdIndex(bool on);

   private:
    // hide copy constructor
    SkinList(const SkinList&) = delete;
    // hide assign op
    SkinList& operator=(const SkinList&) = delete;

   protected slots:
    void directoryChanged(const QString& path);
    void fileChanged(const QString& path);
    bool update();

   private:
    void take(const Listing& listing);
    bool putUnder(const QByteArray& index);
    void writeIndex();
    bool writeNow();

    shared_qobject_ptr<QFileSystemWatcher> m_watcher;
    bool m_isWatching;
    // False only for a Deferred list that has not been given its folder yet.
    bool m_adopted = true;
    QList<SkinModel> m_skinList;
    QDir m_dir;
    MinecraftAccountPtr m_acct;

    KeptFile m_index;
    QTimer m_indexTimer;
    // The index is there but has not been read yet, so the skins show without what it says about them.
    bool m_unread = false;
    bool m_dirty = false;
    bool m_held = false;
    QList<QJsonObject> m_unopened;
};
