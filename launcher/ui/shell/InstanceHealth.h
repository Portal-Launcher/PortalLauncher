// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "ShellNull.h"

namespace Portal {

class InstanceItem;
class InstanceContent;
class ContentItem;

// What is wrong with an instance right now, in plain words, from what is on
// disk: mods that appear twice, files built for another game version or
// loader, and the last crash. Nothing here asks the network.
class InstanceHealth : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QObject* content READ content WRITE setContent NOTIFY contentChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY problemsChanged)
    Q_PROPERTY(QString fixing READ fixing NOTIFY fixingChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
    Q_PROPERTY(double lastChecked READ lastChecked NOTIFY problemsChanged)
    Q_PROPERTY(QVariant crash READ crash NOTIFY crashChanged)
    Q_PROPERTY(QVariant hunt READ hunt CONSTANT)

   public:
    explicit InstanceHealth(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QObject* content() const;
    void setContent(QObject* content);
    QVariantList problems() const { return m_problems; }
    QString fixing() const { return m_fixing; }
    bool checking() const { return m_checking; }
    double lastChecked() const { return m_lastChecked; }
    QVariant crash() const { return m_crash.isEmpty() ? jsNull() : QVariant(m_crash); }
    QVariant hunt() const { return jsNull(); }

    Q_INVOKABLE void fix(const QString& problemId);
    Q_INVOKABLE void check();
    Q_INVOKABLE void dismissCrash();
    // Finding a broken mod by elimination needs launches the launcher does not script.
    Q_INVOKABLE void startHunt() {}
    Q_INVOKABLE void answerHunt(bool) {}
    Q_INVOKABLE void finishHunt(bool) {}
    Q_INVOKABLE void stopHunt() {}

    // What the log and the crash report of the last run say went wrong, as
    // { cause, trigger, suspect }. Empty when nothing did.
    static QVariantMap explain(const QString& logText, const QString& crashReport, const QStringList& installedIds);

   signals:
    void instanceChanged();
    void contentChanged();
    void problemsChanged();
    void fixingChanged();
    void checkingChanged();
    void crashChanged();

   private:
    void rebuild();
    void readCrash();
    ContentItem* suspectItem() const;
    QString dismissKey() const;

    QPointer<InstanceItem> m_item;
    QPointer<InstanceContent> m_content;
    QVariantList m_problems;
    QVariantMap m_crash;
    QString m_fixing;
    bool m_checking = false;
    double m_lastChecked = 0;
    int m_generation = 0;
    QTimer m_soon;
};

}  // namespace Portal
