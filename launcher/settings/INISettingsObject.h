/* Copyright 2013-2021 MultiMC Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <QFuture>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <functional>

#include "settings/INIFile.h"

#include "settings/SettingsObject.h"

class Setting;
class SealedStore;

/*!
 * \brief A settings object that stores its settings in an INIFile.
 */
class INISettingsObject : public SettingsObject {
    Q_OBJECT
   public:
    /** 'paths' is a list of INI files to try, in order, for fallback support. */
    explicit INISettingsObject(QStringList paths, QObject* parent = nullptr);

    explicit INISettingsObject(QString path, QObject* parent = nullptr);

    /** What could not be saved so far is tried once more. */
    ~INISettingsObject() override;

    /*!
     * \brief Gets the path to the INI file.
     * \return The path to the INI file.
     */
    virtual QString filePath() const { return m_filePath; }

    /*!
     * \brief Sets the path to the INI file and reloads it.
     * \param filePath The INI file's new path.
     */
    virtual void setFilePath(const QString& filePath);

    bool reload() override;

    /*!
     * False while the file is there but could not be read. Then nothing is written over it: changes are kept and go on top
     * of what the file says, as soon as it says something. That is tried every now and then, and with every change.
     */
    bool isRead() const override { return !m_unread; }
    bool isSaved() const override { return !m_unread && m_unsaved.isEmpty(); }

    void update(const QString& id, const std::function<QVariant(const QVariant&)>& change) override;

    void suspendSave() override;
    void resumeSave() override;

    // The folder is no longer this one's to write in. Values can still be read and set, for whoever is not done with them.
    void stopSaving();

    // Sets a value and writes the file on a worker thread. Saves asked for meanwhile
    // wait for that write and follow it, so the file never goes back to an older state.
    void setInBackground(const QString& id, const QVariant& value);

    // The values of these settings are kept sealed in `store` instead of in the file. Whoever reads or sets them notices
    // nothing. One that cannot be sealed stays in the file, and one that cannot be opened reads as not set.
    // What is in the file already is left there until settleSealed().
    void setSealed(SealedStore* store, const QStringList& ids);
    // Portal has opened, so nobody goes back to the version before because of this one: what is still in the file moves.
    void settleSealed();
    // Whether the file is without all of them, and whether one of them could not be opened.
    bool allSealed() const;
    bool anyClosed() const;

   protected slots:
    virtual void changeSetting(const Setting& setting, QVariant value) override;
    virtual void resetSetting(const Setting& setting) override;

   protected:
    virtual QVariant retrieveValue(const Setting& setting) override;
    void doSave();

   private:
    using Change = std::function<QVariant(const QVariant&)>;
    struct Unsaved {
        QStringList keys;
        QList<Change> changes;
    };

    INIFile::Load read(INIFile& into, int tries);
    // Puts what was not saved yet on top of what the file says.
    void layOver(INIFile& ini) const;
    // Goes on with what was just read, with that on top.
    void take(INIFile fresh);
    void settleBeforeSaving();
    void remember(const Setting& setting, const QVariant& value);
    bool tryToRead();
    bool folderIsThere() const;
    void retryLater();

    // False when the value has to be in the file after all.
    bool seal(const Setting& setting, const QString& value);
    // What the file on the disk still has for it.
    QByteArray plainOnDisk(const Setting& setting) const;
    QVariant plainValue(const Setting& setting) const;

   protected:
    INIFile m_ini;
    QString m_filePath;

   private:
    // Settings files of older launchers, taken over when there is none of our own.
    QStringList m_olderPaths;
    QMap<QString, Unsaved> m_unsaved;
    Change m_change;
    bool m_unread = false;
    int m_failures = 0;
    bool m_retired = false;
    QTimer* m_retry = nullptr;
    QFuture<bool> m_writing;

    SealedStore* m_sealed = nullptr;
    QStringList m_sealedIds;
    bool m_settled = false;
    // What the file on the disk has for a sealed setting, where that is not what m_ini says.
    QHash<QString, QByteArray> m_leaving;
};
