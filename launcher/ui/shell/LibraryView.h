// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace Portal {

class Library;

// A filtered, sorted, grouped view of the library, cut into rows so a plain
// ListView can virtualize a grid that has section headers.
// rows: [{ kind: "header", group }, { kind: "cards", items: [...] }]
class LibraryView : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY inputsChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY inputsChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY inputsChanged)
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY inputsChanged)
    Q_PROPERTY(int columns READ columns WRITE setColumns NOTIFY inputsChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(QVariantList flat READ flat NOTIFY rowsChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY rowsChanged)

   public:
    explicit LibraryView(QObject* parent = nullptr);

    static void setLibrary(Library* library) { s_library = library; }

    QString search() const { return m_search; }
    void setSearch(const QString& search);
    QString sort() const { return m_sort; }
    void setSort(const QString& sort);
    QString filter() const { return m_filter; }
    void setFilter(const QString& filter);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool grouped);
    int columns() const { return m_columns; }
    void setColumns(int columns);

    QVariantList rows() const { return m_rows; }
    QVariantList flat() const { return m_flat; }
    int matchCount() const { return static_cast<int>(m_flat.size()); }

   signals:
    void inputsChanged();
    void rowsChanged();

   private:
    void schedule();
    void rebuild();

    static Library* s_library;

    QString m_search;
    QString m_sort = QStringLiteral("lastPlayed");
    QString m_filter = QStringLiteral("all");
    bool m_grouped = true;
    int m_columns = 4;
    QVariantList m_rows;
    QVariantList m_flat;
    QTimer m_timer;
};

}  // namespace Portal
