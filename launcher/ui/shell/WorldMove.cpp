// SPDX-License-Identifier: GPL-3.0-only
#include "WorldMove.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>

#include "Application.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "ShellApp.h"
#include "ShellLibrary.h"
#include "UpdatesBackend.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"

namespace Portal {

namespace {

const QString NOTICE = QStringLiteral("worldmove.");

QString minecraftOf(const InstanceItem* item)
{
    MinecraftInstance* instance = item ? item->instance() : nullptr;
    const PackProfile* profile = instance ? instance->loadedPackProfile() : nullptr;
    return profile ? profile->getComponentVersion(QStringLiteral("net.minecraft")) : QString();
}

}  // namespace

WorldMove* WorldMove::s_active = nullptr;

QString WorldMove::handFolder()
{
    return QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal/world-mods"));
}

WorldMove::WorldMove(Library* library, QObject* parent)
    : QObject(parent)
    , m_library(library)
    , m_file(QDir(APPLICATION->dataRoot()).filePath(QStringLiteral("portal/world-moves.json")),
             tr("If you were changing an instance to a newer version just now, look at its mods in the Updates tab before you open a world."))
{
    s_active = this;
    if (const auto data = m_file.read()) {
        const QJsonDocument document = QJsonDocument::fromJson(*data);
        if (!document.isObject())
            m_file.damaged();
        m_moves = document.object().value(QStringLiteral("moves")).toObject();
    }
    connect(NoticeCentre::get(), &NoticeCentre::acted, this, [this](const QString& action, const QString& key) {
        if (action == QLatin1String("worldmove.bring"))
            bring(key.mid(NOTICE.size()));
    });
    if (m_library->loaded())
        begin();
    else
        connect(m_library, &Library::loadedChanged, this, [this] {
            if (m_library->loaded())
                begin();
        });
}

WorldMove::~WorldMove()
{
    if (s_active == this)
        s_active = nullptr;
}

// What was still to do when Portal was last closed, or went without being closed.
void WorldMove::begin()
{
    if (m_begun)
        return;
    m_begun = true;
    for (const QString& id : m_moves.keys()) {
        const InstanceItem* item = m_library->itemFor(id);
        // It may be on a drive that is not plugged in. One whose version did not change yet, or changed since, owes nothing.
        if (!item || minecraftOf(item).isEmpty())
            continue;
        if (owes(id))
            tell(id, true);
        else
            drop(id);
    }
}

QString WorldMove::plan(const QString& instanceId, const QString& worldFolder, const QString& minecraft, const QJsonObject& bring)
{
    const QJsonArray off = bring.value(QStringLiteral("off")).toArray();
    const QJsonArray taken = bring.value(QStringLiteral("taken")).toArray();
    m_left.remove(instanceId);
    if (off.isEmpty() && taken.isEmpty()) {
        drop(instanceId);
        return {};
    }
    m_moves.insert(instanceId, QJsonObject{ { "world", worldFolder }, { "minecraft", minecraft }, { "off", off }, { "taken", taken }, { "at", QDateTime::currentMSecsSinceEpoch() } });
    const QString problem = save();
    if (!problem.isEmpty())
        m_moves.remove(instanceId);
    return problem;
}

void WorldMove::drop(const QString& instanceId)
{
    NoticeCentre::settle(NOTICE + instanceId);
    m_left.remove(instanceId);
    if (!m_moves.contains(instanceId))
        return;
    m_moves.remove(instanceId);
    save();
    emit changed(instanceId);
}

bool WorldMove::owes(const QString& instanceId) const
{
    const QJsonObject move = m_moves.value(instanceId).toObject();
    return !move.isEmpty() && minecraftOf(m_library->itemFor(instanceId)) == move.value(QStringLiteral("minecraft")).toString();
}

void WorldMove::bring(const QString& instanceId, bool seen)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const MinecraftInstance* instance = item ? item->instance() : nullptr;
    if (!instance || m_bringing.contains(instanceId))
        return;
    if (!owes(instanceId)) {
        // The mods were put right in another way, or there was nothing to put right.
        drop(instanceId);
        emit brought(instanceId, true);
        return;
    }
    if (item->running() || item->launching()) {
        if (App::current())
            App::current()->toast(QStringLiteral("info"), tr("Close %1 first").arg(item->name()), tr("The game has its mods open."));
        emit brought(instanceId, false);
        return;
    }
    const QJsonObject move = m_moves.value(instanceId).toObject();
    // Off, not gone: the file stays where it is and can be switched on again.
    const QDir mods(instance->modsRoot());
    int left = 0;
    for (const QJsonValue& one : move.value(QStringLiteral("off")).toArray()) {
        const QString path = mods.filePath(one.toObject().value(QStringLiteral("file")).toString());
        if (QFileInfo(path).isFile() && !QFile::rename(path, path + QStringLiteral(".disabled")))
            left++;
    }
    const QJsonArray taken = move.value(QStringLiteral("taken")).toArray();
    UpdatesBackend* updates = UpdatesBackend::active();
    if (taken.isEmpty() || !updates) {
        ended(instanceId, taken.isEmpty() ? left : -1, seen);
        return;
    }
    m_bringing.insert(instanceId);
    NoticeCentre::settle(NOTICE + instanceId);
    emit changed(instanceId);
    updates->bringAlong(instanceId, taken, [self = QPointer<WorldMove>(this), instanceId, left, seen](int more) {
        if (self)
            self->ended(instanceId, more < 0 ? -1 : left + more, seen);
    });
}

void WorldMove::ended(const QString& instanceId, int left, bool seen)
{
    m_bringing.remove(instanceId);
    if (left == 0) {
        drop(instanceId);
    } else {
        m_left.insert(instanceId, left);
        tell(instanceId, !seen);
    }
    emit changed(instanceId);
    emit brought(instanceId, left == 0);
}

void WorldMove::tell(const QString& instanceId, bool now)
{
    const InstanceItem* item = m_library->itemFor(instanceId);
    const QJsonObject move = m_moves.value(instanceId).toObject();
    if (!item || move.isEmpty())
        return;
    // An update that was cut short on the way is this very thing, so it is not told twice.
    NoticeCentre::settle(QStringLiteral("unfinished.") + instanceId);
    const int left = m_left.value(instanceId, -1);
    Notices::Notice notice;
    notice.key = NOTICE + instanceId;
    notice.stamp = QString::number(static_cast<qint64>(move.value(QStringLiteral("at")).toDouble())) + QLatin1Char('.') + QString::number(left);
    notice.act = Notices::Act::Fix;
    notice.weight = now ? Notices::Weight::Now : Notices::Weight::Soon;
    notice.image = item->icon().toString();
    notice.title = left < 0 ? tr("The mods of %1 did not come along").arg(item->name()) : left == 1 ? tr("1 mod of %1 did not come along").arg(item->name()) : tr("%1 mods of %2 did not come along").arg(left).arg(item->name());
    notice.detail = tr("It is on Minecraft %1 now. Bring them before you open a world in it, or what your worlds have from them is lost.").arg(move.value(QStringLiteral("minecraft")).toString());
    notice.button = tr("Bring them");
    notice.action = QStringLiteral("worldmove.bring");
    NoticeCentre::tell(notice);
}

// Empty when it is on the disk. What it says too much is dropped at the next start.
QString WorldMove::save()
{
    const bool free = m_file.ready([this](const QByteArray& data) {
        const QJsonDocument document = QJsonDocument::fromJson(data);
        const QJsonObject there = document.object().value(QStringLiteral("moves")).toObject();
        for (auto it = there.constBegin(); it != there.constEnd(); ++it) {
            if (!m_moves.contains(it.key()))
                m_moves.insert(it.key(), it.value());
        }
        return document.isObject();
    });
    return free ? m_file.write(QJsonDocument(QJsonObject{ { "version", 1 }, { "moves", m_moves } }).toJson(QJsonDocument::Compact))
                : tr("Portal can't write down what is to be done, because another program has its file open. Try again in a moment.");
}

}  // namespace Portal
