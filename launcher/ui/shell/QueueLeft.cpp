// SPDX-License-Identifier: GPL-3.0-only
#include "QueueLeft.h"

#include <QDateTime>

#include <algorithm>
#include <utility>

#include "ActivityLedger.h"
#include "DiscoverBackend.h"
#include "InstanceItem.h"
#include "NoticesBackend.h"
#include "ShellLibrary.h"
#include "ShellStore.h"
#include "ShellWindow.h"

namespace Portal {

namespace {
const QString kStored = QStringLiteral("installsLeft");
const QString kNotice = QStringLiteral("installs.left");
const QString kCarryOn = QStringLiteral("installs.carryOn");
}  // namespace

QueueLeft* QueueLeft::s_active = nullptr;

QueueLeft::QueueLeft(Window* window) : QObject(window), m_window(window), m_library(window->library())
{
    s_active = this;
    m_before = Discovery::readLeft(m_library->store()->value(kStored).toArray(), QDateTime::currentMSecsSinceEpoch());
    m_soon.setSingleShot(true);
    m_soon.setInterval(300);
    connect(&m_soon, &QTimer::timeout, this, &QueueLeft::look);
    if (Activity* activity = Activity::current()) {
        connect(activity, &Activity::stoppingChanged, this, [this, activity] {
            if (!activity->stopping())
                return;
            if (m_soon.isActive())
                look();
            m_leaving = true;
        });
    }
    if (NoticeCentre* centre = NoticeCentre::get()) {
        connect(centre, &NoticeCentre::acted, this, [this](const QString& action, const QString&) {
            if (action == kCarryOn && (!Window::active() || Window::active() == m_window))
                carryOn();
        });
    }
    if (m_before.isEmpty())
        NoticeCentre::settle(kNotice);
    else
        // Once the window is up and the library is in.
        QTimer::singleShot(4000, this, [this] { offer(0); });
}

QueueLeft::~QueueLeft()
{
    if (s_active == this)
        s_active = nullptr;
}

QueueLeft* QueueLeft::of(Window* window)
{
    if (!window)
        return nullptr;
    auto* there = window->findChild<QueueLeft*>(QString(), Qt::FindDirectChildrenOnly);
    return there ? there : new QueueLeft(window);
}

void QueueLeft::touched(Discover*)
{
    if (s_active && !s_active->m_soon.isActive())
        s_active->m_soon.start();
}

void QueueLeft::look()
{
    m_soon.stop();
    const Discover* discover = Discover::active();
    if (!discover)
        return;
    QList<Discovery::InstallLeft> now = discover->installsLeft();
    if (m_leaving && now.isEmpty())
        return;
    m_leaving = false;
    const qint64 at = QDateTime::currentMSecsSinceEpoch();
    bool same = now.size() == m_now.size();
    for (qsizetype i = 0; i < now.size(); i++) {
        const auto known = std::find_if(m_now.cbegin(), m_now.cend(), [&](const Discovery::InstallLeft& one) { return one.sameAs(now.at(i)); });
        now[i].since = known == m_now.cend() ? at : known->since;
        same = same && known != m_now.cend();
    }
    if (same)
        return;
    m_now = now;
    write();
}

void QueueLeft::write()
{
    m_library->store()->setValue(kStored, Discovery::writeLeft(Discovery::together(m_now, m_before)));
}

void QueueLeft::offer(int tries)
{
    // The files of each instance have to be read to know what went in after all.
    if (!m_library->loaded()) {
        if (tries < 60)
            QTimer::singleShot(1000, this, [this, tries] { offer(tries + 1); });
        return;
    }
    Discover* discover = Discover::active() ? Discover::active() : Discover::ensure(m_library, m_window->app(), m_window);
    if (!discover)
        return;
    bool ready = true;
    for (const Discovery::InstallLeft& one : std::as_const(m_before)) {
        if (!one.instance.isEmpty() && m_library->itemFor(one.instance))
            ready = discover->contentReady(one.instance) && ready;
    }
    if (!ready && tries < 60) {
        QTimer::singleShot(1000, this, [this, tries] { offer(tries + 1); });
        return;
    }
    m_before = Discovery::stillWanted(
        m_before, [discover](const QString& key, const QString& instance) { return discover->hasIn(key, instance); },
        [this](const QString& instance) { return m_library->itemFor(instance) != nullptr; });
    write();
    if (m_before.isEmpty()) {
        NoticeCentre::settle(kNotice);
        return;
    }
    QStringList names;
    qint64 newest = 0;
    int count = 0;
    for (const Discovery::InstallLeft& one : std::as_const(m_before)) {
        names.append(one.title);
        newest = std::max(newest, one.since);
        count += std::max(1, static_cast<int>(one.many.size()));
    }
    names.removeDuplicates();
    Notices::Notice notice;
    notice.key = kNotice;
    // Said once for each time some were left.
    notice.stamp = QString::number(newest);
    notice.act = Notices::Act::Fix;
    notice.weight = Notices::Weight::Soon;
    notice.icon = QStringLiteral("download");
    notice.title = tr("%n installs were still waiting when Portal closed", nullptr, count);
    notice.detail = names.size() > 3 ? tr("%1 and %n more", "names of mods or packs", static_cast<int>(names.size()) - 2).arg(names.mid(0, 2).join(QStringLiteral(", "))) : names.join(QStringLiteral(", "));
    notice.button = tr("Carry on");
    notice.action = kCarryOn;
    notice.until = newest + Discovery::kInstallsLeftFor;
    NoticeCentre::tell(notice);
}

void QueueLeft::carryOn()
{
    Discover* discover = Discover::active() ? Discover::active() : Discover::ensure(m_library, m_window->app(), m_window);
    if (!discover || m_before.isEmpty())
        return;
    const QList<Discovery::InstallLeft> going = Discovery::stillWanted(
        std::exchange(m_before, {}), [discover](const QString& key, const QString& instance) { return discover->hasIn(key, instance); },
        [this](const QString& instance) { return m_library->itemFor(instance) != nullptr; });
    NoticeCentre::settle(kNotice);
    for (const Discovery::InstallLeft& one : going)
        discover->takeUp(one);
    // Those are in the queue now, which is written down as it changes.
    look();
    write();
}

}  // namespace Portal
