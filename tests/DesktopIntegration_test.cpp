// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "BuildConfig.h"
#include "DesktopIntegration.h"

using namespace DesktopIntegration;

namespace {

const QByteArray kBundled =
    "[Desktop Entry]\n"
    "Version=1.0\n"
    "Name=Portal Launcher\n"
    "Type=Application\n"
    "Exec=portallauncher %U\n"
    "Icon=io.github.portal_launcher.PortalLauncher\n"
    "MimeType=x-scheme-handler/modrinth;\n";

const QString kEntry = QStringLiteral("/applications/io.github.portal_launcher.PortalLauncher.desktop");

bool put(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray get(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// An AppImage, its unpacked folder and a home of their own
struct Rig {
    QTemporaryDir dir;
    Places places;
    Rig(const QString& imageName = QStringLiteral("PortalLauncher-Linux-x86_64.AppImage"))
    {
        places.appImage = dir.filePath(QStringLiteral("Downloads/") + imageName);
        places.appDir = dir.filePath(QStringLiteral("mount"));
        places.dataHome = dir.filePath(QStringLiteral("home/.local/share"));
        places.stateFile = dir.filePath(QStringLiteral("data/appimage-menu-entry"));
        put(places.appImage, "ELF");
        put(places.appDir + QStringLiteral("/share/applications/io.github.portal_launcher.PortalLauncher.desktop"), kBundled);
        put(places.appDir + QStringLiteral("/share/icons/hicolor/256x256/apps/io.github.portal_launcher.PortalLauncher.png"), "PNG");
        put(places.appDir + QStringLiteral("/share/icons/hicolor/scalable/apps/io.github.portal_launcher.PortalLauncher.svg"), "<svg/>");
        put(places.appDir + QStringLiteral("/share/mime/packages/io.github.portal_launcher.PortalLauncher.xml"), "<mime-info/>");
    }
    QString entry() const { return places.dataHome + kEntry; }
};

}  // namespace

class DesktopIntegrationTest : public QObject {
    Q_OBJECT

   private slots:
    void theEntryStartsThisAppImage()
    {
        const QByteArray e = entryFor(kBundled, QStringLiteral("/home/sam/Apps/PortalLauncher-Linux-x86_64.AppImage"));
        QVERIFY2(e.contains("\nExec=/home/sam/Apps/PortalLauncher-Linux-x86_64.AppImage %U\n"), e.constData());
        QVERIFY(isOurs(e));
        QVERIFY(e.contains("Icon=io.github.portal_launcher.PortalLauncher\n"));
        QVERIFY(!isOurs(kBundled));
    }

    void aPathWithSpacesAndSignsIsQuotedAsTheSpecAsks()
    {
        const QByteArray e = entryFor(kBundled, QStringLiteral("/home/sam/My Apps/50% $off/Portal.AppImage"));
        QVERIFY2(e.contains("\nExec=\"/home/sam/My Apps/50%% \\\\$off/Portal.AppImage\" %U\n"), e.constData());
    }

    void itIsMadeWithItsIconsAndPackType()
    {
        Rig r;
        QCOMPARE(keep(r.places, false), Outcome::Written);
        QVERIFY(isOurs(get(r.entry())));
        QVERIFY(get(r.entry()).contains(("Exec=" + r.places.appImage + " %U").toUtf8()));
        QCOMPARE(get(r.places.dataHome + QStringLiteral("/icons/hicolor/256x256/apps/io.github.portal_launcher.PortalLauncher.png")),
                 QByteArray("PNG"));
        QCOMPARE(get(r.places.dataHome + QStringLiteral("/icons/hicolor/scalable/apps/io.github.portal_launcher.PortalLauncher.svg")),
                 QByteArray("<svg/>"));
        QCOMPARE(get(r.places.dataHome + QStringLiteral("/mime/packages/io.github.portal_launcher.PortalLauncher.xml")),
                 QByteArray("<mime-info/>"));
        QVERIFY(QFileInfo::exists(r.places.stateFile));
        QCOMPARE(keep(r.places, false), Outcome::AlreadyRight);
    }

    void itFollowsTheFileWhenItMoves()
    {
        Rig r;
        QCOMPARE(keep(r.places, false), Outcome::Written);
        const QString moved = r.dir.filePath(QStringLiteral("Apps/PortalLauncher-Linux-x86_64.AppImage"));
        put(moved, "ELF");
        Places p = r.places;
        p.appImage = moved;
        QCOMPARE(keep(p, false), Outcome::Written);
        QVERIFY(get(r.entry()).contains(("Exec=" + moved + " %U").toUtf8()));
    }

    void anEntrySomebodyDeletedStaysDeleted()
    {
        Rig r;
        QCOMPARE(keep(r.places, false), Outcome::Written);
        QVERIFY(QFile::remove(r.entry()));
        QCOMPARE(keep(r.places, false), Outcome::Removed);
        QVERIFY(!QFileInfo::exists(r.entry()));
    }

    void anEntryItDidNotWriteIsLeftAlone()
    {
        Rig r;
        put(r.entry(), kBundled);  // a distribution's package, say
        QCOMPARE(keep(r.places, false), Outcome::OthersEntry);
        QCOMPARE(get(r.entry()), kBundled);
    }

    void anotherToolsEntryForThisAppImageIsNotDoubled()
    {
        Rig r;
        put(r.places.dataHome + QStringLiteral("/applications/appimagekit_0123-Portal_Launcher.desktop"),
            ("[Desktop Entry]\nName=Portal Launcher\nExec=" + r.places.appImage + " %U\n").toUtf8());
        QCOMPARE(keep(r.places, false), Outcome::OthersEntry);
        QVERIFY(!QFileInfo::exists(r.entry()));
    }

    // A desktop only offers Portal for what its menu entry names: a link type missing there opens nothing.
    void theShippedEntryNamesEverythingPortalOpens()
    {
        QByteArray shipped = get(QStringLiteral(PORTAL_DESKTOP_FILE));
        QVERIFY(!shipped.isEmpty());
        shipped.replace("@Launcher_APP_BINARY_NAME@", BuildConfig.LAUNCHER_APP_BINARY_NAME.toUtf8());
        QStringList named;
        for (const QByteArray& line : shipped.split('\n')) {
            if (line.startsWith("MimeType="))
                named = QString::fromUtf8(line.mid(9).trimmed()).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        }
        QVERIFY(opens().contains(QStringLiteral("x-scheme-handler/portal")));
        for (const QString& type : opens())
            QVERIFY2(named.contains(type), qPrintable(type));
    }

    void outsideAnAppImageNothingHappens()
    {
        Rig r;
        Places p = r.places;
        p.appImage.clear();
        QCOMPARE(keep(p, false), Outcome::NotAnAppImage);
        p.appImage = r.dir.filePath(QStringLiteral("nothing-here.AppImage"));
        QCOMPARE(keep(p, false), Outcome::NotAnAppImage);
        QVERIFY(!QFileInfo::exists(r.entry()));
    }
};

QTEST_GUILESS_MAIN(DesktopIntegrationTest)

#include "DesktopIntegration_test.moc"
