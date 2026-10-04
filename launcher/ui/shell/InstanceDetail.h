// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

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

// The launcher has no benchmark, so there is nothing to measure here. The
// object exists so the page can be written once; has("performance") on the
// detail is false and the page does not draw it.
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
class InstanceDetail : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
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

   public:
    explicit InstanceDetail(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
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

    // Whether this launcher can do what the page is about to show. The page
    // hides whatever answers false, so nothing on it is made up.
    Q_INVOKABLE bool has(const QString& name) const;

   signals:
    void instanceChanged();
    void loaderVersionChanged();

   private:
    QPointer<InstanceItem> m_item;
    InstanceContent* m_content;
    InstanceWorlds* m_worlds;
    InstanceServers* m_servers;
    InstanceScreenshots* m_screenshots;
    InstanceLog* m_log;
    InstanceHealth* m_health;
    InstanceSharing* m_sharing;
    InstancePerformance* m_performance;
    InstanceSettings* m_settings;
};

}  // namespace Portal
