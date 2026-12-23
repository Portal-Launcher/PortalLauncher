// SPDX-License-Identifier: GPL-3.0-only
#include "ShellPalette.h"

#include <QCoreApplication>
#include <QPointer>
#include <QtConcurrentRun>

#include <algorithm>

#include "BaseInstance.h"
#include "InstanceItem.h"
#include "ShellLibrary.h"

namespace Portal {

PaletteBackend::PaletteBackend(Library* library, QObject* parent) : QObject(parent), m_library(library) {}

void PaletteBackend::refresh()
{
    if (m_busy) {
        m_again = true;
        return;
    }
    struct Request {
        QString id;
        QString root;
        Palette::InstanceScan cached;
    };
    QList<Request> requests;
    for (const InstanceItem* item : m_library->instances()) {
        if (item->instance())
            requests.append({ item->instanceId(), item->instance()->gameRoot(), m_scans.value(item->instanceId()) });
    }

    m_busy = true;
    QPointer<PaletteBackend> self(this);
    (void)QtConcurrent::run([self, requests] {
        Result result;
        for (const Request& request : requests)
            result.scans.insert(request.id, Palette::scanInstance(request.root, &request.cached));
        QMetaObject::invokeMethod(
            qApp,
            [self, result] {
                if (self)
                    self->arrived(result);
            },
            Qt::QueuedConnection);
    });
}

void PaletteBackend::arrived(const Result& result)
{
    m_busy = false;
    bool differs = !m_ready || result.scans.size() != m_scans.size();
    for (auto it = result.scans.cbegin(); it != result.scans.cend() && !differs; ++it) {
        const auto old = m_scans.constFind(it.key());
        differs = old == m_scans.cend() || old->stamp != it->stamp;
    }
    // Instances that are gone drop out with the old table.
    m_scans = result.scans;
    m_ready = true;
    if (differs) {
        m_revision++;
        emit changed();
    }
    if (m_again) {
        m_again = false;
        refresh();
    }
}

QVariantList PaletteBackend::find(const QString& text, int perKind) const
{
    QVariantList out;
    const QStringList words = Palette::words(text);
    if (words.isEmpty() || m_scans.isEmpty())
        return out;

    // The instance played last comes first when two things match equally well.
    // (The time is read from each instance's settings, so once each, not once per comparison.)
    struct Entry {
        double when;
        QString id;
    };
    QList<Entry> all;
    all.reserve(m_library->instances().size());
    for (const InstanceItem* item : m_library->instances())
        all.append({ item->lastPlayed(), item->instanceId() });
    std::stable_sort(all.begin(), all.end(), [](const Entry& a, const Entry& b) { return a.when > b.when; });
    QStringList order;
    order.reserve(all.size());
    for (const Entry& entry : std::as_const(all))
        order.append(entry.id);

    static const struct {
        Palette::Item::Kind kind;
        const char* name;
    } kinds[] = { { Palette::Item::World, "world" }, { Palette::Item::Server, "server" }, { Palette::Item::Mod, "mod" },
                  { Palette::Item::ResourcePack, "resourcepack" }, { Palette::Item::ShaderPack, "shaderpack" } };
    for (const auto& kind : kinds) {
        for (const Palette::Hit& hit : Palette::find(order, m_scans, kind.kind, words, perKind)) {
            const InstanceItem* owner = m_library->itemFor(hit.instanceId);
            if (!owner)
                continue;
            const Palette::Item& item = m_scans.constFind(hit.instanceId)->items.at(hit.index);
            out.append(QVariantMap{ { "kind", QString::fromLatin1(kind.name) },
                                    { "instanceId", hit.instanceId },
                                    { "instanceName", owner->name() },
                                    { "name", item.name },
                                    { "key", item.key },
                                    { "off", item.off },
                                    { "instances", hit.instances } });
        }
    }
    return out;
}

}  // namespace Portal
