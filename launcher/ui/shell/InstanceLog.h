// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class LaunchTask;
class LogModel;
namespace Portal {
class LogUpload;
}

namespace Portal {

class InstanceItem;

// The rows of the console, for a list that draws only what is on screen.
class LogLines : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

   public:
    enum Roles { TextRole = Qt::UserRole + 1, LevelRole };

    explicit LogLines(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_text.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return static_cast<int>(m_text.size()); }

    void append(const QStringList& lines, const QList<int>& levels);
    void clear();
    void trimFront(int n);

    QString textAt(int i) const { return m_text.at(i); }
    const QString& lowerAt(int i) const { return m_lower.at(i); }
    int levelAt(int i) const { return m_level.at(i); }
    QString joined() const { return m_text.join(QLatin1Char('\n')); }

   signals:
    void countChanged();

   private:
    QStringList m_text;
    QStringList m_lower;
    QList<int> m_level;
};

// The game's console: the run in progress, or the last one left on disk.
class InstanceLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* instance READ instance WRITE setInstance NOTIFY instanceChanged)
    Q_PROPERTY(QObject* lines READ lines CONSTANT)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY countsChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY countsChanged)
    Q_PROPERTY(bool live READ live NOTIFY liveChanged)
    Q_PROPERTY(int crashLine READ crashLine NOTIFY crashLineChanged)
    Q_PROPERTY(int maxLines READ maxLines CONSTANT)
    Q_PROPERTY(bool uploading READ uploading NOTIFY uploadChanged)
    // The link the last upload of this log made, the service uploads go to, and whether the person has
    // already said yes to sending logs there (the page asks once per service).
    Q_PROPERTY(QString uploadLink READ uploadLink NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadHost READ uploadHost NOTIFY uploadChanged)
    Q_PROPERTY(bool uploadAgreed READ uploadAgreed NOTIFY uploadChanged)
    Q_PROPERTY(QString uploadError READ uploadError NOTIFY uploadChanged)
    // Nothing is read until the page says the console is on screen, and it is let go again when it is not.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QVariantList logs READ logs NOTIFY logsChanged)
    Q_PROPERTY(QString selectedLog READ selectedLog WRITE setSelectedLog NOTIFY selectedLogChanged)

   public:
    explicit InstanceLog(QObject* parent = nullptr);

    QObject* instance() const;
    void setInstance(QObject* instance);
    QObject* lines() const { return m_lines; }
    int warningCount() const { return m_warnings; }
    int errorCount() const { return m_errors; }
    bool live() const;
    int crashLine() const { return m_crashLine; }
    int maxLines() const { return 20000; }
    bool uploading() const;
    QString uploadLink() const { return m_uploadLink; }
    QString uploadHost() const;
    bool uploadAgreed() const;
    QString uploadError() const { return m_uploadError; }
    bool active() const { return m_active; }
    void setActive(bool on);

    QVariantList logs() const { return m_logs; }
    QString selectedLog() const { return m_selectedLog; }
    void setSelectedLog(const QString& id);
    Q_INVOKABLE void refreshLogs();
    Q_INVOKABLE void clear();
    Q_INVOKABLE QVariantList find(const QString& query) const;
    Q_INVOKABLE QVariantList atLevel(int level) const;
    Q_INVOKABLE void copyAll();
    Q_INVOKABLE void copyLine(int index);
    Q_INVOKABLE void openFolder();
    // Sends the log on screen, with what names the person taken out. gree records the yes to the question.
    Q_INVOKABLE void upload(bool agree = false);
    Q_INVOKABLE void copyLink();

    // Level of a console line: 0 plain, 1 warning, 2 error. A line of a stack
    // trace takes the level of the line it belongs to.
    static int levelOf(const QString& line, int previous);
    // Where the last block of errors begins, or -1.
    static int crashStart(const QList<int>& levels, const QStringList& lines);

   signals:
    void instanceChanged();
    void countsChanged();
    void liveChanged();
    void crashLineChanged();
    void trimmed(int removed);
    void activeChanged();
    void logsChanged();
    void selectedLogChanged();
    void uploadChanged();

   private:
    void start();
    void loadFromDisk();
    void follow(LaunchTask* task);
    void push(const QStringList& lines, const QList<int>& levels);
    void flushPending();
    void recompute();

    QPointer<InstanceItem> m_item;
    LogLines* m_lines;
    int m_warnings = 0;
    int m_errors = 0;
    int m_crashLine = -1;
    int m_generation = 0;
    int m_previous = 0;
    bool m_active = false;
    QVariantList m_logs;
    QString m_selectedLog;
    QPointer<LogModel> m_source;
    QList<QMetaObject::Connection> m_links;
    QStringList m_pendingText;
    QList<int> m_pendingLevel;
    QTimer m_flush;
    LogUpload* m_upload = nullptr;
    QString m_uploadLink;
    QString m_uploadError;
};

}  // namespace Portal
