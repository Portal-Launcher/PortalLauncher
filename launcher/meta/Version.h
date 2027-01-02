/* Copyright 2015-2021 MultiMC Contributors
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

#include "../Version.h"
#include "BaseVersion.h"

#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <memory>

#include "Result.h"
#include "minecraft/VersionFile.h"

#include "BaseEntity.h"

#include "JsonFormat.h"

namespace Meta {

class VersionList;

class Version : public QObject, public BaseVersion, public BaseEntity {
    Q_OBJECT

   public:
    using Ptr = std::shared_ptr<Version>;

    explicit Version(const QString& uid, const QString& version);
    virtual ~Version() = default;

    QString descriptor() const override;
    QString name() const override;
    QString typeString() const override;

    QString uid() const { return m_uid; }
    QString version() const { return m_version; }
    QString type() const { return m_type; }
    QDateTime time() const;
    qint64 rawTime() const { return m_time; }
    const Meta::RequireSet& requiredSet() const { return m_requires ? *m_requires : s_nothing; }
    const Meta::RequireSet& conflictsSet() const { return m_conflicts ? *m_conflicts : s_nothing; }
    VersionFilePtr data() const { return m_data; }
    bool isRecommended() const { return m_recommended; }
    bool isLoaded() const override { return m_data != nullptr && BaseEntity::isLoaded(); }

    void merge(const Version::Ptr& other);
    void mergeFromList(const Version::Ptr& other);
    Result<> parse(const QJsonObject& obj) override;

    QString localFilename() const override;

    ::Version toComparableVersion() const;

   public:  // for usage by format parsers only
    void setType(const QString& type);
    void setTime(qint64 time);
    void setRequires(const Meta::RequireSet& reqs, const Meta::RequireSet& conflicts);
    // The same for versions that ask for the same: a loader has a few hundred for each Minecraft.
    void shareRequires(const std::shared_ptr<const RequireSet>& reqs, const std::shared_ptr<const RequireSet>& conflicts);
    void setVolatile(bool volatile_);
    void setRecommended(bool recommended);
    void setProvidesRecommendations();
    void setData(const VersionFilePtr& data);

    // The list this is in, which passes on what changes here. One pointer, and not three connections for
    // each of the thousands of versions there are.
    void setList(VersionList* list) { m_list = list; }
    VersionList* list() const { return m_list; }

   private:
    bool m_providesRecommendations = false;
    bool m_recommended = false;
    QString m_name;
    QString m_uid;
    QString m_version;
    QString m_type;
    qint64 m_time = 0;
    std::shared_ptr<const RequireSet> m_requires;
    std::shared_ptr<const RequireSet> m_conflicts;
    static const RequireSet s_nothing;
    VersionList* m_list = nullptr;
    bool m_volatile = false;
    VersionFilePtr m_data;
};
}  // namespace Meta

Q_DECLARE_METATYPE(Meta::Version::Ptr)
