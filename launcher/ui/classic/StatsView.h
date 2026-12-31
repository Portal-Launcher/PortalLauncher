// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QWidget>

#include "ui/pages/BasePage.h"

class BaseInstance;
class QComboBox;
class QLabel;
class QTabWidget;
class QTreeWidget;

namespace Portal {
class PeopleBackend;
class StatsBackend;
}

/** Bars of how long was played each day, week or month, in the colours of the widget theme. */
class PlayChart : public QWidget {
    Q_OBJECT

   public:
    explicit PlayChart(QWidget* parent = nullptr);

    // `what` is days, weeks or months.
    void show(const QVariantList& buckets, const QString& what);
    QSize sizeHint() const override { return { 480, 170 }; }
    QSize minimumSizeHint() const override { return { 240, 120 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

   private:
    QRect plot() const;
    int barAt(int x) const;
    QString nameOf(int bar) const;

    QVariantList m_buckets;
    QString m_what;
    int m_over = -1;
};

/** Play time and what Minecraft counted in every world, for one instance or for all of them. */
class StatsView : public QWidget {
    Q_OBJECT

   public:
    // Without an id: all instances, with a list to pick one from.
    explicit StatsView(const QString& instanceId, QWidget* parent = nullptr);

    void open();

   private:
    void fill();
    void fillPlay();
    void fillInstances();
    void fillPlaces();
    void fillTop();

    QPointer<Portal::StatsBackend> m_stats;
    QPointer<Portal::PeopleBackend> m_people;
    const bool m_all;
    QString m_id;
    QVariantMap m_play;
    QTimer m_soon;

    QComboBox* m_which = nullptr;
    QTabWidget* m_tabs;
    QList<QLabel*> m_facts;
    QLabel* m_note;
    QComboBox* m_span;
    PlayChart* m_chart;
    QTreeWidget* m_instances = nullptr;
    QTreeWidget* m_places;
    QLabel* m_reading;
    QComboBox* m_kind;
    QTreeWidget* m_top;
    QLabel* m_topOf;
};

class StatsDialog : public QDialog {
    Q_OBJECT

   public:
    explicit StatsDialog(QWidget* parent = nullptr);
};

/** The same as a page of the instance window. */
class StatsPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit StatsPage(BaseInstance* instance, QWidget* parent = nullptr);

    QString displayName() const override { return tr("Statistics"); }
    QIcon icon() const override;
    QString id() const override { return "statistics"; }
    bool shouldDisplay() const override;
    void openedImpl() override;

   private:
    QString m_id;
    StatsView* m_view = nullptr;
};
