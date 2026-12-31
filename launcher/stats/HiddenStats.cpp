// SPDX-License-Identifier: GPL-3.0-only
#include "HiddenStats.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"

namespace Portal {

namespace {

const char* kSetting = "StatsHiddenInstances";

QString uuidOf(const QString& instanceId)
{
    BaseInstance* instance = APPLICATION->instances()->getInstanceById(instanceId);
    return instance ? instance->settings()->get("uuid").toString() : QString();
}

bool there(const QString& instanceId)
{
    return APPLICATION->instances()->getInstanceById(instanceId) != nullptr;
}

}  // namespace

HiddenStats* HiddenStats::get()
{
    static HiddenStats* hidden = new HiddenStats(qApp);
    return hidden;
}

HiddenStats::HiddenStats(QObject* parent) : QObject(parent) {}

QHash<QString, QString> HiddenStats::kept() const
{
    QHash<QString, QString> out;
    const QJsonObject all = QJsonDocument::fromJson(APPLICATION->settings()->get(kSetting).toString().toUtf8()).object();
    for (auto it = all.constBegin(); it != all.constEnd(); ++it)
        out.insert(it.key(), it.value().toString());
    return out;
}

bool HiddenStats::has(const QString& instanceId) const
{
    const QHash<QString, QString> all = kept();
    if (all.isEmpty() || instanceId.isEmpty())
        return false;
    const QString uuid = uuidOf(instanceId);
    if (const auto one = all.constFind(instanceId); one != all.cend())
        return !there(instanceId) || one->isEmpty() || *one == uuid;
    if (uuid.isEmpty())
        return false;
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (*it == uuid && !there(it.key()))
            return true;
    }
    return false;
}

void HiddenStats::set(const QString& instanceId, bool hidden)
{
    if (instanceId.isEmpty() || has(instanceId) == hidden)
        return;
    QHash<QString, QString> all = kept();
    const QString uuid = uuidOf(instanceId);
    if (hidden) {
        all.insert(instanceId, uuid);
    } else {
        all.remove(instanceId);
        // Under the name its folder had before, too.
        all.removeIf([&uuid](const QHash<QString, QString>::iterator& it) { return !uuid.isEmpty() && *it == uuid && !there(it.key()); });
    }
    QJsonObject out;
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        out.insert(it.key(), it.value());
    APPLICATION->settings()->set(kSetting, out.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
    emit changed();
}

QSet<QString> HiddenStats::ids() const
{
    QSet<QString> out;
    const QHash<QString, QString> all = kept();
    if (all.isEmpty())
        return out;
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        if (has(it.key()))
            out.insert(it.key());
    }
    InstanceList* list = APPLICATION->instances();
    for (int i = 0; i < list->count(); ++i) {
        if (const QString id = list->at(i)->id(); has(id))
            out.insert(id);
    }
    return out;
}

}  // namespace Portal
