// SPDX-License-Identifier: GPL-3.0-only
#include <QTest>

#include "portalsettings/PaneIndex.h"

using namespace PortalSettings;

class SettingsIndexTest : public QObject {
    Q_OBJECT

   private slots:
    void readsTheWordsOfEveryRow()
    {
        const QString source = QStringLiteral(
            "SettingsToggleRow {\n"
            "    label: qsTr(\"Steadier frames\")\n"
            "    description: pane.runtimeTunes ? qsTr(\"Runtime boost picks it\")\n"
            "                                   : qsTr(\"Sets Java's garbage collector up\")\n"
            "    keywords: \"gc g1 aikar\"\n"
            "    store: pane.more\n"
            "    settingKey: \"gcTuning\"\n"
            "    tip: qsTr(\"Not a row word\")\n"
            "}\n");
        const PaneIndex index = indexPane(source);
        QVERIFY(index.text.contains("steadier frames"));
        QVERIFY(index.text.contains("runtime boost picks it"));
        QVERIFY(index.text.contains("garbage collector"));
        QVERIFY(index.text.contains("aikar"));
        QVERIFY(!index.text.contains("not a row word"));
        QCOMPARE(index.keys, QStringList{ "gcTuning" });
    }

    void readsSeveralKeysOnce()
    {
        const QString source = QStringLiteral(
            "settingKeys: [\"windowWidth\", \"windowHeight\"]\n"
            "keys: [\"windowWidth\"]\n"
            "key: \"maximized\"\n");
        QCOMPARE(indexPane(source).keys, (QStringList{ "windowWidth", "windowHeight", "maximized" }));
    }

    void readsEscapedQuotes()
    {
        const PaneIndex index = indexPane(QStringLiteral("title: qsTr(\"Use \\\"this\\\" Java\")\n"));
        QCOMPARE(index.text, QStringLiteral("use \"this\" java"));
    }

    void stopsAfterTheField()
    {
        const PaneIndex index = indexPane(QStringLiteral("label: qsTr(\"Memory\")\nwidth: 20\n: qsTr(\"stray\")\n"));
        QCOMPARE(index.text, QStringLiteral("memory"));
    }
};

QTEST_GUILESS_MAIN(SettingsIndexTest)

#include "SettingsIndex_test.moc"
