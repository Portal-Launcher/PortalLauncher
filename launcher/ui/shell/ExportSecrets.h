// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <memory>

#include "ExportSift.h"

namespace Portal {

// What an export page says about files that may hold something private: the ones that were found, each with why, and
// whether it goes in all the same. Looking happens on a worker, as soon as the page is open and again whenever what
// goes in has changed.
class ExportSecrets : public QAbstractListModel {
    Q_OBJECT
    // "" (nothing asked yet), "looking", "clear", "found", "cancelled", or "failed" (the folder cannot be read)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY stateChanged)
    Q_PROPERTY(int includedCount READ includedCount NOTIFY includedChanged)
    // Text files too big to look through, or that could not be opened.
    Q_PROPERTY(QStringList notLookedInto READ notLookedInto NOTIFY stateChanged)
    // Whether a server that is kept private stays out of this export.
    Q_PROPERTY(bool serversLeftOut READ serversLeftOut NOTIFY stateChanged)

   public:
    enum Roles { PathRole = Qt::UserRole + 1, WhyRole, NeededRole, IncludedRole };

    explicit ExportSecrets(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(m_found.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString state() const { return m_state; }
    int count() const { return static_cast<int>(m_found.size()); }
    int includedCount() const;
    QStringList notLookedInto() const { return m_notLookedInto; }
    bool serversLeftOut() const { return m_servers; }

    // What was included, as an export has to be told.
    QSet<QString> included() const;
    std::shared_ptr<SecretScan::Memory> memory() const { return m_memory; }

    void look(const ExportSift::Ask& ask);
    // Forgets what was found and what was included.
    void forget();
    // The last look of an export itself, right before it writes. True when it found nothing the person has not seen
    // here; otherwise it shows what is new and the export has to wait for an answer.
    bool agrees(const ExportSift::Answer& answer);
    // A sentence for after an export: how many files stayed here. Empty when none did.
    static QString stayed(const ExportSift::Answer& answer);

    Q_INVOKABLE void setIncluded(int row, bool on);
    Q_INVOKABLE void stop();
    // After it was stopped.
    Q_INVOKABLE void again();

   signals:
    void stateChanged();
    void includedChanged();

   private:
    void show(const ExportSift::Answer& answer);
    void setState(const QString& state);
    void drop();

    QList<SecretScan::Found> m_found;
    QSet<QString> m_included;
    QStringList m_notLookedInto;
    bool m_servers = false;
    QString m_state;
    ExportSift::Ask m_ask;
    QPointer<ExportSift::SiftTask> m_task;
    std::shared_ptr<SecretScan::Memory> m_memory = std::make_shared<SecretScan::Memory>();
};

}  // namespace Portal
