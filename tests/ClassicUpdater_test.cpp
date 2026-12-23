// SPDX-License-Identifier: GPL-3.0-only
// When the classic updater looks for updates by itself (updater/PrismExternalUpdater), and that its
// timer rests once Portal's own update service has taken over.
#include <QCoreApplication>
#include <QEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>

#include "updater/PrismExternalUpdater.h"

namespace {

// Counts how often a timer that belongs to nobody fires: the updater's own is one.
class TimerCount : public QObject {
   public:
    TimerCount() { qApp->installEventFilter(this); }
    int fired = 0;

   protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::Timer && !object->parent() && qobject_cast<QTimer*>(object))
            fired++;
        return false;
    }
};

}  // namespace

class ClassicUpdaterTest : public QObject {
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_data;
    int m_looks = 0;

    QString file() const { return m_data->filePath(QStringLiteral("portallauncher_update.cfg")); }

    std::unique_ptr<PrismExternalUpdater> updater()
    {
        return std::make_unique<PrismExternalUpdater>(nullptr, m_data->path(), m_data->path(), [this] {
            m_looks++;
            return true;
        });
    }

   private slots:
    void init()
    {
        m_data = std::make_unique<QTemporaryDir>();
        QVERIFY(m_data->isValid());
        m_looks = 0;
    }

    void aLookThatIsDueHappensOnce_data()
    {
        QTest::addColumn<QString>("last");
        QTest::newRow("never looked") << QString();
        QTest::newRow("long ago") << QStringLiteral("2020-01-01T10:00:00");
    }
    void aLookThatIsDueHappensOnce()
    {
        QFETCH(QString, last);
        if (!last.isEmpty())
            QSettings(file(), QSettings::IniFormat).setValue(QStringLiteral("last_check"), last);
        TimerCount count;
        const auto one = updater();
        QTRY_COMPARE(m_looks, 1);
        QTest::qWait(200);
        QCOMPARE(m_looks, 1);
        QCOMPARE(count.fired, 1);
    }

    void restsOnceItStandsDown_data() { aLookThatIsDueHappensOnce_data(); }
    void restsOnceItStandsDown()
    {
        QFETCH(QString, last);
        if (!last.isEmpty())
            QSettings(file(), QSettings::IniFormat).setValue(QStringLiteral("last_check"), last);
        TimerCount count;
        const auto one = updater();
        one->standDown();
        QTest::qWait(200);
        // The settings page of the classic window can still be saved.
        one->setAutomaticallyChecksForUpdates(true);
        one->setUpdateCheckInterval(3600);
        QTest::qWait(200);
        QCOMPARE(m_looks, 0);
        QCOMPARE(count.fired, 0);
        QCOMPARE(one->getUpdateCheckInterval(), 3600.0);
    }
};

QTEST_GUILESS_MAIN(ClassicUpdaterTest)

#include "ClassicUpdater_test.moc"
