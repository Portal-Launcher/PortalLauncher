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

#include <QHash>
#include <QObject>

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

    void suspendSave() override;
    void resumeSave() override;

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
    // False when the value has to be in the file after all.
    bool seal(const Setting& setting, const QString& value);
    // What the file on the disk still has for it.
    QByteArray plainOnDisk(const Setting& setting) const;
    QVariant plainValue(const Setting& setting) const;

   protected:
    INIFile m_ini;
    QString m_filePath;

   private:
    SealedStore* m_sealed = nullptr;
    QStringList m_sealedIds;
    bool m_settled = false;
    // Taken out of m_ini, but the file was not saved since.
    QHash<QString, QByteArray> m_leaving;
};
