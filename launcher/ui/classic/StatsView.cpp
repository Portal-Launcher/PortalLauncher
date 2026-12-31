// SPDX-License-Identifier: GPL-3.0-only
#include "StatsView.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "Application.h"
#include "BaseInstance.h"
#include "ClassicWords.h"
#include "InstanceList.h"
#include "icons/IconList.h"
#include "ui/shell/PeopleBackend.h"
#include "ui/shell/ShellWindow.h"
#include "ui/shell/StatsBackend.h"

using namespace Classic;

namespace {
enum PlaceRole { PlaceKey = Qt::UserRole, PlaceInstance = Qt::UserRole + 2 };

// The numbers at the top, in the order they are read. What stands behind each is in fillPlay().
constexpr int FACT_COLUMNS = 2;

QTreeWidget* table(QWidget* parent, const QStringList& columns)
{
    auto* tree = new QTreeWidget(parent);
    tree->setHeaderLabels(columns);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setUniformRowHeights(true);
    tree->setAllColumnsShowFocus(true);
    tree->setSortingEnabled(true);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < columns.size(); i++) {
        tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
        tree->headerItem()->setTextAlignment(i, Qt::AlignRight | Qt::AlignVCenter);
    }
    return tree;
}

QString nameOfInstance(const QString& id)
{
    const auto* instance = APPLICATION->instances()->getInstanceById(id);
    return instance ? instance->name() : StatsView::tr("Deleted instance");
}

// Full hours or full minutes for the line at the top of the chart.
double roundedTop(double seconds)
{
    for (const int step : { 600, 1800, 3600, 7200, 14400, 21600, 36000, 72000, 180000, 360000 })
        if (seconds <= step)
            return step;
    return std::ceil(seconds / 360000) * 360000;
}
}  // namespace

// ---- the chart

PlayChart::PlayChart(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PlayChart::show(const QVariantList& buckets, const QString& what)
{
    m_buckets = buckets;
    m_what = what;
    m_over = -1;
    double sum = 0;
    for (const QVariant& one : buckets)
        sum += number(one.toMap(), "seconds");
    setAccessibleName(tr("Play time, %1 in all").arg(played(sum)));
    update();
}

QRect PlayChart::plot() const
{
    const int line = fontMetrics().height();
    return rect().adjusted(fontMetrics().horizontalAdvance(QStringLiteral("000 min")) + 10, line / 2 + 2, -4, -line - 6);
}

int PlayChart::barAt(int x) const
{
    const QRect area = plot();
    if (m_buckets.isEmpty() || x < area.left() || x > area.right())
        return -1;
    return std::min<int>((x - area.left()) * m_buckets.size() / area.width(), m_buckets.size() - 1);
}

QString PlayChart::nameOf(int bar) const
{
    const QDate date = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(number(m_buckets.at(bar).toMap(), "start"))).date();
    if (m_what == QLatin1String("months"))
        return QLocale().toString(date, QStringLiteral("MMMM yyyy"));
    if (m_what == QLatin1String("weeks"))
        return tr("Week of %1").arg(QLocale().toString(date, QLocale::ShortFormat));
    return QLocale().toString(date, QStringLiteral("dddd, ")) + QLocale().toString(date, QLocale::ShortFormat);
}

void PlayChart::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    const QRect area = plot();
    const QPalette& colors = palette();
    painter.fillRect(rect(), colors.base());

    double most = 0;
    for (const QVariant& one : m_buckets)
        most = std::max(most, number(one.toMap(), "seconds"));
    const double top = roundedTop(most);

    QColor faint = colors.color(QPalette::Text);
    faint.setAlphaF(0.14f);
    QColor quiet = colors.color(QPalette::Text);
    quiet.setAlphaF(0.7f);
    const int line = fontMetrics().height();
    for (int i = 0; i <= 2; i++) {
        const int y = area.bottom() - area.height() * i / 2;
        painter.setPen(faint);
        painter.drawLine(area.left(), y, area.right(), y);
        painter.setPen(quiet);
        painter.drawText(QRect(0, y - line / 2, area.left() - 6, line), Qt::AlignRight | Qt::AlignVCenter, i == 0 ? QStringLiteral("0") : played(top * i / 2));
    }
    if (m_buckets.isEmpty())
        return;

    const double step = static_cast<double>(area.width()) / m_buckets.size();
    const int gap = step > 14 ? 4 : 2;
    int wordsEnd = -1000;
    for (int i = 0; i < m_buckets.size(); i++) {
        const double seconds = number(m_buckets.at(i).toMap(), "seconds");
        const int left = area.left() + static_cast<int>(step * i) + gap / 2;
        const int width = std::max(2, static_cast<int>(step) - gap);
        if (seconds > 0) {
            const int height = std::max(2, static_cast<int>(area.height() * seconds / top));
            QColor fill = colors.color(QPalette::Highlight);
            if (i == m_over)
                fill = fill.lightness() > 140 ? fill.darker(115) : fill.lighter(125);
            painter.fillRect(left, area.bottom() - height, width, height, fill);
        }
        // As many dates as fit without touching.
        const QDate date = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(number(m_buckets.at(i).toMap(), "start"))).date();
        const QString said = m_what == QLatin1String("months") ? QLocale().toString(date, QStringLiteral("MMM")) : QLocale().toString(date, QStringLiteral("d MMM"));
        const int wide = fontMetrics().horizontalAdvance(said);
        const int at = std::clamp(left + width / 2 - wide / 2, area.left(), area.right() - wide);
        if (at > wordsEnd + 12) {
            painter.setPen(quiet);
            painter.drawText(at, area.bottom() + 4 + fontMetrics().ascent(), said);
            wordsEnd = at + wide;
        }
    }
}

void PlayChart::mouseMoveEvent(QMouseEvent* event)
{
    const int over = barAt(event->position().toPoint().x());
    if (over == m_over)
        return;
    m_over = over;
    update();
    if (over < 0) {
        QToolTip::hideText();
        return;
    }
    const QVariantMap bucket = m_buckets.at(over).toMap();
    QStringList lines{ nameOf(over), number(bucket, "seconds") > 0 ? played(number(bucket, "seconds")) : tr("Not played") };
    const QVariantList parts = bucket.value(QStringLiteral("played")).toList();
    if (parts.size() > 1)
        for (const QVariant& one : parts)
            lines.append(tr("%1: %2").arg(nameOfInstance(word(one.toMap(), "instanceId")), played(number(one.toMap(), "seconds"))));
    QToolTip::showText(event->globalPosition().toPoint(), lines.join(QLatin1Char('\n')), this);
}

void PlayChart::leaveEvent(QEvent*)
{
    m_over = -1;
    update();
}

// ---- the view

StatsView::StatsView(const QString& instanceId, QWidget* parent)
    : QWidget(parent), m_stats(Portal::StatsBackend::of(Portal::Window::active())), m_all(instanceId.isEmpty()), m_id(instanceId)
{
    if (auto* window = Portal::Window::active())
        m_people = Portal::PeopleBackend::of(window);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);

    if (m_all) {
        auto* row = new QHBoxLayout;
        auto* label = new QLabel(tr("&Show:"), this);
        m_which = new QComboBox(this);
        m_which->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_which->addItem(tr("All instances"), QString());
        QList<BaseInstance*> all;
        for (int i = 0; i < APPLICATION->instances()->count(); i++)
            all.append(APPLICATION->instances()->at(i));
        std::sort(all.begin(), all.end(), [](const BaseInstance* a, const BaseInstance* b) { return QString::localeAwareCompare(a->name(), b->name()) < 0; });
        for (const BaseInstance* one : all)
            m_which->addItem(APPLICATION->icons()->getIcon(one->iconKey()), one->name(), one->id());
        label->setBuddy(m_which);
        row->addWidget(label);
        row->addWidget(m_which, 1);
        column->addLayout(row);
        connect(m_which, &QComboBox::currentIndexChanged, this, [this] {
            m_id = m_which->currentData().toString();
            open();
        });
    }

    m_tabs = new QTabWidget(this);
    column->addWidget(m_tabs, 1);

    // Play time
    auto* time = new QWidget(m_tabs);
    auto* timeColumn = new QVBoxLayout(time);
    auto* facts = new QGridLayout;
    facts->setHorizontalSpacing(16);
    const QStringList names{ tr("Total play time:"), tr("Last played:"), tr("Today:"), tr("Last session:"), tr("Last 30 days:"), tr("Longest session:"),
                             tr("Sessions:"), tr("Days in a row:"), tr("Days played:"), tr("Crashes:") };
    for (int i = 0; i < names.size(); i++) {
        auto* name = new QLabel(names.at(i), time);
        auto* value = new QLabel(time);
        value->setTextFormat(Qt::PlainText);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont bold = value->font();
        bold.setBold(true);
        value->setFont(bold);
        const int across = i % FACT_COLUMNS * 2;
        facts->addWidget(name, i / FACT_COLUMNS, across);
        facts->addWidget(value, i / FACT_COLUMNS, across + 1);
        facts->setColumnStretch(across + 1, 1);
        m_facts.append(value);
    }
    timeColumn->addLayout(facts);
    m_note = new QLabel(time);
    m_note->setWordWrap(true);
    timeColumn->addWidget(m_note);
    auto* chartHead = new QHBoxLayout;
    m_span = new QComboBox(time);
    m_span->addItem(tr("Last 30 days"), QStringLiteral("days"));
    m_span->addItem(tr("Last 12 weeks"), QStringLiteral("weeks"));
    m_span->addItem(tr("Last 12 months"), QStringLiteral("months"));
    m_span->setAccessibleName(tr("Time the chart shows"));
    chartHead->addWidget(m_span);
    chartHead->addStretch(1);
    timeColumn->addLayout(chartHead);
    m_chart = new PlayChart(time);
    timeColumn->addWidget(m_chart, 1);
    m_tabs->addTab(time, tr("Play Time"));
    connect(m_span, &QComboBox::currentIndexChanged, this, [this] { m_chart->show(m_play.value(m_span->currentData().toString()).toList(), m_span->currentData().toString()); });

    if (m_all) {
        m_instances = table(m_tabs, { tr("Instance"), tr("Time"), tr("Sessions"), tr("Last played") });
        m_instances->sortByColumn(1, Qt::DescendingOrder);
        m_instances->setToolTip(tr("Double-click an instance to see its own statistics."));
        m_tabs->addTab(m_instances, tr("Instances"));
        connect(m_instances, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
            const int at = m_which->findData(item->data(0, PlaceInstance));
            if (at >= 0)
                m_which->setCurrentIndex(at);
        });
    }

    // Worlds and servers
    auto* worlds = new QWidget(m_tabs);
    auto* worldsColumn = new QVBoxLayout(worlds);
    auto* split = new QSplitter(Qt::Vertical, worlds);
    m_places = table(split, { tr("World or server"), tr("Last played"), tr("Mined"), tr("Placed"), tr("Mobs killed"), tr("Deaths"), tr("Distance"), tr("Advancements") });
    m_places->sortByColumn(1, Qt::DescendingOrder);
    auto* below = new QWidget(split);
    auto* belowColumn = new QVBoxLayout(below);
    belowColumn->setContentsMargins(0, 0, 0, 0);
    auto* topRow = new QHBoxLayout;
    m_kind = new QComboBox(below);
    const QList<QPair<QString, QString>> kinds{ { "mined", tr("Most mined") }, { "placed", tr("Most placed") }, { "crafted", tr("Most crafted") }, { "used", tr("Most used") },
                                                { "broken", tr("Most worn out") }, { "picked_up", tr("Most picked up") }, { "dropped", tr("Most dropped") },
                                                { "killed", tr("Most killed") }, { "killed_by", tr("Killed by") } };
    for (const auto& [kind, name] : kinds)
        m_kind->addItem(name, kind);
    m_topOf = new QLabel(below);
    m_topOf->setTextFormat(Qt::PlainText);
    topRow->addWidget(m_kind);
    topRow->addWidget(m_topOf, 1);
    belowColumn->addLayout(topRow);
    m_top = table(below, { tr("Name"), tr("Count") });
    m_top->sortByColumn(1, Qt::DescendingOrder);
    belowColumn->addWidget(m_top, 1);
    split->setChildrenCollapsible(false);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    worldsColumn->addWidget(split, 1);
    m_reading = new QLabel(worlds);
    m_reading->setWordWrap(true);
    worldsColumn->addWidget(m_reading);
    m_tabs->addTab(worlds, tr("Worlds and Servers"));
    connect(m_kind, &QComboBox::currentIndexChanged, this, &StatsView::fillTop);
    connect(m_places, &QTreeWidget::itemSelectionChanged, this, &StatsView::fillTop);

    m_soon.setSingleShot(true);
    m_soon.setInterval(120);
    connect(&m_soon, &QTimer::timeout, this, &StatsView::fill);
    if (m_stats) {
        connect(m_stats, &Portal::StatsBackend::revisionChanged, &m_soon, qOverload<>(&QTimer::start));
        connect(m_stats, &Portal::StatsBackend::readingChanged, &m_soon, qOverload<>(&QTimer::start));
        if (m_people)
            connect(m_people, &Portal::PeopleBackend::lifeChanged, &m_soon, qOverload<>(&QTimer::start));
    }
}

void StatsView::open()
{
    if (!m_stats)
        return;
    if (m_id.isEmpty())
        m_stats->wantEverything();
    else
        m_stats->want(m_id);
    if (m_instances)
        m_tabs->setTabVisible(m_tabs->indexOf(m_instances), m_id.isEmpty());
    fill();
}

void StatsView::fill()
{
    if (!m_stats)
        return;
    fillPlay();
    if (m_instances)
        fillInstances();
    fillPlaces();
}

void StatsView::fillPlay()
{
    m_play = m_stats->play(m_id);
    const QVariantMap& play = m_play;
    double month = 0;
    for (const QVariant& one : play.value(QStringLiteral("days")).toList())
        month += number(one.toMap(), "seconds");
    const double lastStart = number(play, "lastStart");
    const int streak = play.value(QStringLiteral("streak")).toInt();
    const int best = play.value(QStringLiteral("bestStreak")).toInt();
    const int crashes = play.value(QStringLiteral("crashes")).toInt();
    const QString longestAt = day(number(play, "longestAt"));
    const bool any = number(play, "sessions") > 0;
    const QString none = tr("None yet");
    // Everything together is the number the profile says: sessions added up count a copied instance twice.
    double total = number(play, "total");
    if (m_id.isEmpty() && m_people) {
        const QVariantMap life = m_people->life();
        if (number(life, "total") >= 3600 && !life.value(QStringLiteral("shared")).toBool())
            total = number(life, "total");
    }
    const QStringList values{ played(total),
                              lastStart > 0 ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(lastStart)), QLocale::ShortFormat) : tr("Never"),
                              played(number(play, "today")),
                              any ? played(number(play, "lastSeconds")) : none,
                              played(month),
                              !any ? none : longestAt.isEmpty() ? played(number(play, "longest")) : tr("%1, on %2").arg(played(number(play, "longest")), longestAt),
                              count(number(play, "sessions")),
                              best > streak ? tr("%1 (most: %2)").arg(streak).arg(best) : QString::number(streak),
                              count(number(play, "daysPlayed")),
                              count(crashes) };
    for (int i = 0; i < m_facts.size(); i++)
        m_facts.at(i)->setText(values.at(i));

    QStringList notes;
    if (!any && total <= 0)
        notes.append(m_id.isEmpty() ? tr("Nothing has been played yet. How long and when you play shows up here.") : tr("This instance has not been played yet."));
    if (play.value(QStringLiteral("recording")).toBool() == false && play.contains(QStringLiteral("recording")))
        notes.append(tr("Play time is not being recorded. You can turn it on in the settings, under Minecraft."));
    if (m_stats->historySetAside())
        notes.append(tr("The play history file could not be read, so earlier sessions are missing."));
    m_note->setText(notes.join(QLatin1Char(' ')));
    m_note->setVisible(!notes.isEmpty());

    const QString span = m_span->currentData().toString();
    m_chart->show(play.value(span).toList(), span);
}

void StatsView::fillInstances()
{
    const QString chosen = m_instances->currentItem() ? m_instances->currentItem()->data(0, PlaceInstance).toString() : QString();
    m_instances->setSortingEnabled(false);
    m_instances->clear();
    for (const QVariant& value : m_play.value(QStringLiteral("instances")).toList()) {
        const QVariantMap one = value.toMap();
        const QString id = word(one, "instanceId");
        const auto* instance = APPLICATION->instances()->getInstanceById(id);
        auto* row = new Row(m_instances);
        row->setText(0, nameOfInstance(id));
        row->setIcon(0, APPLICATION->icons()->getIcon(instance ? instance->iconKey() : QStringLiteral("default")));
        row->setData(0, PlaceInstance, id);
        row->set(1, played(number(one, "seconds")), number(one, "seconds"));
        row->set(2, count(number(one, "sessions")), number(one, "sessions"));
        row->set(3, day(number(one, "last")), number(one, "last"));
        if (id == chosen)
            m_instances->setCurrentItem(row);
    }
    m_instances->setSortingEnabled(true);
}

void StatsView::fillPlaces()
{
    const auto* now = m_places->currentItem();
    const QString chosen = now ? now->data(0, PlaceInstance).toString() + QLatin1Char('\n') + now->data(0, PlaceKey).toString() : QString();
    const QVariantMap game = m_id.isEmpty() ? QVariantMap() : m_stats->game(m_id);
    const QVariantList places = m_id.isEmpty() ? m_stats->places() : game.value(QStringLiteral("places")).toList();
    {
        const QSignalBlocker still(m_places);
        m_places->setSortingEnabled(false);
        m_places->clear();
        for (const QVariant& value : places) {
            const QVariantMap place = value.toMap();
            auto* row = new Row(m_places);
            const QString instance = m_id.isEmpty() ? word(place, "instanceId") : m_id;
            row->setText(0, m_id.isEmpty() ? tr("%1 (%2)").arg(word(place, "name"), nameOfInstance(instance)) : word(place, "name"));
            row->setIcon(0, QIcon::fromTheme(word(place, "kind") == QLatin1String("world") ? "worlds" : "server"));
            row->setToolTip(0, row->text(0));
            row->setData(0, PlaceKey, word(place, "key"));
            row->setData(0, PlaceInstance, instance);
            row->set(1, number(place, "lastPlayed") > 0 ? day(number(place, "lastPlayed")) : tr("Never"), number(place, "lastPlayed"));
            row->set(2, count(number(place, "mined")), number(place, "mined"));
            row->set(3, count(number(place, "placed")), number(place, "placed"));
            row->set(4, count(number(place, "killed")), number(place, "killed"));
            row->set(5, count(number(place, "deaths")), number(place, "deaths"));
            row->set(6, distance(number(place, "distance")), number(place, "distance"));
            row->set(7, count(number(place, "advancements")), number(place, "advancements"));
            if (!chosen.isEmpty() && instance + QLatin1Char('\n') + word(place, "key") == chosen)
                m_places->setCurrentItem(row);
        }
        m_places->setSortingEnabled(true);
    }
    const bool reading = m_stats->reading() || m_stats->waiting() > 0;
    const int unreadable = game.value(QStringLiteral("unreadable")).toInt();
    m_reading->setText(reading            ? tr("Reading your worlds...")
                       : places.isEmpty() ? tr("Minecraft's own counts for each world show up here once you have played in one.")
                       : unreadable > 0   ? tr("%n world(s) could not be read.", "", unreadable)
                                          : QString());
    m_reading->setVisible(!m_reading->text().isEmpty());
    fillTop();
}

void StatsView::fillTop()
{
    if (!m_stats)
        return;
    const auto* chosen = m_places->currentItem();
    const QString instance = chosen ? chosen->data(0, PlaceInstance).toString() : m_id;
    const QVariantMap all = m_stats->breakdown(instance, chosen ? chosen->data(0, PlaceKey).toString() : QString());
    m_topOf->setText(chosen ? tr("in %1").arg(chosen->text(0)) : tr("in all of them together"));
    m_top->setSortingEnabled(false);
    m_top->clear();
    for (const QVariant& value : all.value(QStringLiteral("top")).toMap().value(m_kind->currentData().toString()).toList()) {
        const QVariantMap one = value.toMap();
        auto* row = new Row(m_top);
        row->setText(0, word(one, "name"));
        row->setToolTip(0, word(one, "id"));
        row->set(1, count(number(one, "n")), number(one, "n"));
    }
    m_top->setSortingEnabled(true);
}

// ---- where it stands

StatsDialog::StatsDialog(QWidget* parent) : QDialog(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Statistics"));
    setWindowIcon(QIcon::fromTheme("status-good"));
    auto* column = new QVBoxLayout(this);
    auto* view = new StatsView(QString(), this);
    column->addWidget(view, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->button(QDialogButtonBox::Close)->setText(tr("Close"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    column->addWidget(buttons);
    resize(820, 600);
    view->open();
}

StatsPage::StatsPage(BaseInstance* instance, QWidget* parent) : QWidget(parent), m_id(instance->id())
{
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
}

QIcon StatsPage::icon() const
{
    return QIcon::fromTheme("status-good");
}

bool StatsPage::shouldDisplay() const
{
    const auto* window = Portal::Window::active();
    return window && window->behindClassic();
}

void StatsPage::openedImpl()
{
    // Its worlds are only read once somebody looks.
    if (!m_view) {
        m_view = new StatsView(m_id, this);
        layout()->addWidget(m_view);
    }
    m_view->open();
}
