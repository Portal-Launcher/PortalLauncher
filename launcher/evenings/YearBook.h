// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QTimeZone>

#include "KeptFile.h"

// The years as the account last told them, kept on this PC (portal-years.json) so that the page has them offline and
// asks at most once a day. Plain Qt, so it can be tested.
namespace Portal::Evenings {

class YearBook {
   public:
    static constexpr int kFormat = 1;

    struct Copy {
        qint64 at = 0;  // when it was fetched, ms since 1970
        QJsonObject body;
        bool operator==(const Copy&) const = default;
    };

    explicit YearBook(const QString& path) : m_file(path) {}

    // A damaged file is set aside; one from a later Portal is read and never written.
    void load();
    Copy copy(const QString& account, int year) const { return m_years.value(account).value(year); }
    void put(const QString& account, int year, const Copy& copy);
    // True when there was something of that account, or of any with an empty one.
    bool forget(const QString& account);

    // Whether the service is to be asked: this year at most once a day, a past one once more after it is over. A fortnight
    // later, because another PC may bring its last evenings only then.
    bool due(const QString& account, int year, qint64 now, const QTimeZone& zone) const;
    // What the page shows of an answer, and no more of it: the whole one can be some hundred kilobytes.
    static QJsonObject slim(const QJsonObject& answer);

    QByteArray toBytes() const;
    bool ready();
    void written() { m_file.written(); }
    QString path() const { return m_file.path(); }
    bool later() const { return m_later; }

   private:
    bool take(const QByteArray& data);

    KeptFile m_file;
    bool m_later = false;
    // Forgotten before the file could be read: it does not come back with it.
    bool m_forgotten = false;
    QHash<QString, QHash<int, Copy>> m_years;
};

}  // namespace Portal::Evenings
