// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace Portal {

class InstanceItem;
class InstanceContent;
class InstanceWorlds;
class InstanceServers;
class InstanceScreenshots;
class InstanceLog;
class InstanceHealth;
class InstanceSharing;
class InstanceSettings;
class InstanceGame;
class InstanceTransfer;

// The launcher has no benchmark and no runtime boost, so there is nothing to
// measure here. The object exists so the page can be written once;
// has("performance") on the detail is false and the page does not draw it.
class InstancePerformance : public QObject {
    Q_OBJECT
    Q_PROPERTY(double measuredAt READ zero CONSTANT)
    Q_PROPERTY(int startupSeconds READ none CONSTANT)
    Q_PROPERTY(int averageFps READ none CONSTANT)
    Q_PROPERTY(int lowFps READ none CONSTANT)
    Q_PROPERTY(int baselineStartupSeconds READ none CONSTANT)
    Q_PROPERTY(int baselineFps READ none CONSTANT)
    Q_PROPERTY(bool benchmarking READ no CONSTANT)
    Q_PROPERTY(double progress READ zero CONSTANT)
    Q_PROPERTY(QString stage READ stage CONSTANT)

   public:
    using QObject::QObject;
    double zero() const { return 0; }
    int none() const { return 0; }
    bool no() const { return false; }
    QString stage() const { return {}; }
    Q_INVOKABLE void runBenchmark() {}
    Q_INVOKABLE void cancelBenchmark() {}
};

// Everything the instance page needs about one instance beyond what the
// library list holds: one object per concern, all of them created with the
// page and pointed at whichever instance it shows.
//
// Pointing them at another instance is not free (folders are watched, lists
// are read), so it does not happen all at once. What the banner shows comes
// from the instance itself and is there at once. The parts the open tab
// (`view`) draws follow one per turn of the event loop, so no frame carries
// more than one of them. The others wait until their tab is opened, or for a
// quiet moment a little later so the counts on the tab strip fill in. `ready`
// says which parts already speak for the instance on screen.
class InstanceDetail : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    // The tab that is open: overview, content, worlds, servers, screenshots, logs or settings.
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)
    // { content, health, worlds, servers, screenshots, log }: true once that part shows the instance.
    Q_PROPERTY(QVariantMap ready READ ready NOTIFY readyChanged)
    // The parts in the order they were pointed at the instance, for scripted checks.
    Q_PROPERTY(QStringList bound READ bound NOTIFY readyChanged)
    Q_PROPERTY(QString loaderVersion READ loaderVersion NOTIFY loaderVersionChanged)
    Q_PROPERTY(QVariantList playtimeDaily READ playtimeDaily NOTIFY instanceChanged)
    Q_PROPERTY(QObject* content READ content CONSTANT)
    Q_PROPERTY(QObject* worlds READ worlds CONSTANT)
    Q_PROPERTY(QObject* servers READ servers CONSTANT)
    Q_PROPERTY(QObject* screenshots READ screenshots CONSTANT)
    Q_PROPERTY(QObject* log READ log CONSTANT)
    Q_PROPERTY(QObject* health READ health CONSTANT)
    Q_PROPERTY(QObject* sharing READ sharing CONSTANT)
    Q_PROPERTY(QObject* performance READ performance CONSTANT)
    Q_PROPERTY(QObject* settings READ settings CONSTANT)
    Q_PROPERTY(QObject* game READ game CONSTANT)
    Q_PROPERTY(QObject* transfer READ transfer CONSTANT)

   public:
    explicit InstanceDetail(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QString view() const { return m_view; }
    void setView(const QString& view);
    QVariantMap ready() const;
    QStringList bound() const { return m_bound; }
    QString loaderVersion() const;
    // The launcher keeps one total, not a day by day record.
    QVariantList playtimeDaily() const { return {}; }
    QObject* content() const;
    QObject* worlds() const;
    QObject* servers() const;
    QObject* screenshots() const;
    QObject* log() const;
    QObject* health() const;
    QObject* sharing() const;
    QObject* performance() const;
    QObject* settings() const;
    QObject* game() const;
    QObject* transfer() const;

    // Whether this launcher can do what the page is about to show. The page
    // hides whatever answers false, so nothing on it is made up.
    Q_INVOKABLE bool has(const QString& name) const;

    // Every part that is bound in stages, in the order they are bound when nothing asks for one sooner.
    static QStringList parts();
    // The parts a tab draws, in the order they have to be bound (the health checks read the content).
    static QStringList partsFor(const QString& view);
    // The whole order for an instance that arrives while `view` is open: that tab's parts, then the rest.
    static QStringList bindOrder(const QString& view);

   signals:
    void instanceChanged();
    void viewChanged();
    void readyChanged();
    void loaderVersionChanged();

   private:
    void bind(QString part);
    void bindNext();

    QPointer<InstanceItem> m_item;
    QString m_view = QStringLiteral("overview");
    // Parts still pointing at the instance shown before, in the order they will be bound.
    QStringList m_waiting;
    // How many at the front of that list belong to the open tab.
    int m_urgent = 0;
    QStringList m_bound;
    QTimer m_step;
    InstanceContent* m_content;
    InstanceWorlds* m_worlds;
    InstanceServers* m_servers;
    InstanceScreenshots* m_screenshots;
    InstanceLog* m_log;
    InstanceHealth* m_health;
    InstanceSharing* m_sharing;
    InstancePerformance* m_performance;
    InstanceSettings* m_settings;
    InstanceGame* m_game;
    InstanceTransfer* m_transfer;
};

}  // namespace Portal
