// SPDX-License-Identifier: GPL-3.0-only
// Pages that strangers wrote: a mod's description, what changed in a version. They are drawn by Qt's own text, which
// fetches what a page names while it lays it out. So the question here is put to that text itself: given this page,
// what does it ask for? Not whether the page looks clean, which only covers what somebody thought of.
#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFile>
#include <QLabel>
#include <QElapsedTimer>
#include <QApplication>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>

#include "CleanHtml.h"
#include "DesktopServices.h"
#include "discover/DiscoverParse.h"
#include "ui/widgets/InfoFrame.h"
#include "ui/widgets/PageTextView.h"

namespace {

// Qt's text, writing down everything it asks for.
class Asking : public QTextDocument {
   public:
    QStringList asked;

    explicit Asking(const QString& html)
    {
        setHtml(html);
        setTextWidth(600);
        // Laying it out is when pictures and backgrounds are fetched
        (void)size();
        for (QTextBlock block = begin(); block.isValid(); block = block.next())
            (void)documentLayout()->blockBoundingRect(block);
    }

    QStringList links() const
    {
        QStringList out;
        for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
            for (auto at = block.begin(); !at.atEnd(); ++at) {
                if (at.fragment().charFormat().isAnchor() && !at.fragment().charFormat().anchorHref().isEmpty())
                    out.append(at.fragment().charFormat().anchorHref());
            }
        }
        return out;
    }

   protected:
    QVariant loadResource(int type, const QUrl& name) override
    {
        Q_UNUSED(type)
        asked.append(name.toString());
        return {};
    }
};

QString own(const QString& address)
{
    return QStringLiteral("image://ours/") + QString::fromLatin1(QUrl::toPercentEncoding(address));
}

QStringList foreign(const Asking& page)
{
    QStringList out;
    for (const QString& one : page.asked) {
        // a picture that was left without an address asks for none
        if (!one.isEmpty() && !one.startsWith(QLatin1String("image://ours/")) && !one.startsWith(QLatin1String("image://discover/")))
            out.append(one);
    }
    for (const QString& link : page.links()) {
        if (!link.startsWith(QLatin1String("http://")) && !link.startsWith(QLatin1String("https://")))
            out.append(link);
    }
    return out;
}

}  // namespace

class CleanHtmlTest : public QObject {
    Q_OBJECT

    QList<QUrl> m_opened;

   public slots:
    void opened(const QUrl& url) { m_opened.append(url); }

   private slots:
    void nothingIsFetchedFromAnywhereElse_data()
    {
        QTest::addColumn<QString>("page");
        // Whether Qt asks for something when the page is drawn as it is, so the row is known to test something.
        QTest::addColumn<bool>("asks");
        const QString there = QStringLiteral("file://192.0.2.1/share/a.png");
        QTest::newRow("a picture") << QStringLiteral("<img src=\"%1\">").arg(there) << true;
        QTest::newRow("a space before the name") << QStringLiteral("<div>\n< img src=\"%1\">\n</div>").arg(there) << true;
        QTest::newRow("a table's background") << QStringLiteral("<table background=\"%1\"><tr><td>x</td></tr></table>").arg(there) << true;
        QTest::newRow("a cell's background") << QStringLiteral("<table><tr><td background=\"%1\">x</td></tr></table>").arg(there) << true;
        QTest::newRow("a style") << QStringLiteral("<p style=\"background-image:url(%1)\">x</p>").arg(there) << true;
        QTest::newRow("a style sheet") << QStringLiteral("<link rel=\"stylesheet\" type=\"text/css\" href=\"%1\">x").arg(there) << false;
        QTest::newRow("an import") << QStringLiteral("<style>@import url(%1);</style>x").arg(there) << false;
        QTest::newRow("the body") << QStringLiteral("<body background=\"%1\">x</body>").arg(there) << false;
        QTest::newRow("a list's picture") << QStringLiteral("<ul style=\"list-style-image:url(%1)\"><li>x</li></ul>").arg(there) << false;
        QTest::newRow("letters written as numbers") << QStringLiteral("<img src=\"&#102;ile://192.0.2.1/share/a.png\">") << true;
        QTest::newRow("a back slash path") << QStringLiteral("<img src='\\\\192.0.2.1\\share\\a.png'>") << true;
        QTest::newRow("only slashes") << QStringLiteral("<img src=//192.0.2.1/share/a.png>") << true;
        QTest::newRow("a quoted >") << QStringLiteral("<img alt=\">\" src=\"%1\">").arg(there) << true;
        QTest::newRow("two sources") << QStringLiteral("<img src=\"https://example.org/a.png\" src=\"%1\">").arg(there) << true;
        QTest::newRow("never closed") << QStringLiteral("x <img src=\"%1\" ").arg(there) << false;
        QTest::newRow("inside a comment that ends early") << QStringLiteral("<!--> <img src=\"%1\"> -->").arg(there) << false;
        QTest::newRow("a file on this PC") << QStringLiteral("<img src=\"file:///C:/Windows/win.ini\">") << true;
        QTest::newRow("a picture in a tag that goes") << QStringLiteral("<sc<script></script>ript><im<script></script>g src=\"%1\">").arg(there) << false;
        QTest::newRow("a file as a link") << QStringLiteral("<a href=\"%1\">x</a>").arg(there) << true;
        QTest::newRow("a program as a link") << QStringLiteral("<a href=\"ms-msdt:/id\">x</a>") << true;
    }

    // The views of the older pages and dialogs, whatever sets their text.
    void theViewsDoNotEither_data() { nothingIsFetchedFromAnywhereElse_data(); }
    void theViewsDoNotEither()
    {
        QFETCH(QString, page);
        PageTextView view;
        view.setHtml(page);
        QCOMPARE(foreign(Asking(view.toHtml())), QStringList());
        view.setText(page + "<br>");
        QCOMPARE(foreign(Asking(view.toHtml())), QStringList());
    }

    void aViewKeepsAPicturesSize()
    {
        const auto same = [](const QString& at) { return at; };
        QCOMPARE(CleanHtml::rebuilt("<img src='https://example.org/b.jpg' width=300 height='20px'>", same, CleanHtml::Sizes::Kept),
                 QString("<img src=\"https://example.org/b.jpg\" width=\"300\" height=\"20\" />"));
        QCOMPARE(CleanHtml::rebuilt("<img src='https://example.org/b.jpg' width='100%' height='x\" y'>", same, CleanHtml::Sizes::Kept),
                 QString("<img src=\"https://example.org/b.jpg\" width=\"100%\" />"));
    }

    void nothingIsFetchedFromAnywhereElse()
    {
        QFETCH(QString, page);
        QFETCH(bool, asks);
        if (asks)
            QVERIFY(!foreign(Asking(page)).isEmpty());
        QCOMPARE(foreign(Asking(CleanHtml::rebuilt(page, own))), QStringList());
        QCOMPARE(foreign(Asking(CleanHtml::rebuilt(page, nullptr))), QStringList());
        // As the pages in the window get it, written as HTML and as Markdown
        QCOMPARE(foreign(Asking(Discovery::descriptionHtml(page, false))), QStringList());
        QCOMPARE(foreign(Asking(Discovery::descriptionHtml(page, true))), QStringList());
        // The full page, where a web picture is asked for as it is
        const QRegularExpression notWeb(QStringLiteral("^(?!https?://)"));
        QCOMPARE(foreign(Asking(Discovery::projectDescriptionHtml(page, false))).filter(notWeb), QStringList());
        QCOMPARE(foreign(Asking(Discovery::projectDescriptionHtml(page, true))).filter(notWeb), QStringList());
    }

    // Pages nobody thought of: pieces of tags, quotes and addresses in any order.
    void nothingIsFetchedWhateverThePageIs()
    {
        static const QStringList pieces = {
            "<", ">", "/", " ", "\n", "\t", "\"", "'", "=", "!", "?", "--", "<!--", "-->", "&lt;", "&#60;", "&quot;", "&", ";", "x",
            "img", "< img", "<img", "</", "table", "<table", "<td", "<tr>", "<div", "<p", "<a", "</a>", "<body", "<style>", "</style>",
            "<svg>", "</svg>", "<script>", "</script>", "<link", "<object", "<pre>", "</pre>", "<br", "<li", " src=", " href=",
            " background=", " style=", " align=", "background-image:url(", ")", "file://192.0.2.1/s/a.png", "\\\\192.0.2.1\\s\\a.png",
            "https://example.org/a.png", "//192.0.2.1/a.png", "ftp://a/b", "]]>", "<![CDATA[", QString(QChar(0)),
        };
        QRandomGenerator random(20261221);
        int asked = 0;
        for (int round = 0; round < 4000; round++) {
            QString page;
            for (int i = random.bounded(3, 26); i > 0; i--)
                page += pieces.at(random.bounded(int(pieces.size())));
            if (round % 2 == 0)
                asked += foreign(Asking(page)).isEmpty() ? 0 : 1;
            const QString clean = CleanHtml::rebuilt(page, own);
            const QStringList out = foreign(Asking(clean));
            QVERIFY2(out.isEmpty(), qPrintable(page + QStringLiteral("\n=> ") + clean + QStringLiteral("\n=> ") + out.join(QLatin1Char(' '))));
        }
        // The pieces do make pages that ask, or this would say nothing
        QVERIFY2(asked > 5, qPrintable(QString::number(asked)));
    }

    void whatIsThereToReadStays()
    {
        QCOMPARE(CleanHtml::rebuilt("<p align=\"center\" onclick=\"x()\">Some <b class='y'>bold</b> words</p>", own), QString("<p align=\"center\">Some <b>bold</b> words</p>"));
        QCOMPARE(CleanHtml::rebuilt("TPS < 20 and 3 <4 & more", own), QString("TPS &lt; 20 and 3 &lt;4 & more"));
        QCOMPARE(CleanHtml::rebuilt("a &lt;b&gt; &amp;amp;", own), QString("a &lt;b&gt; &amp;amp;"));
        QCOMPARE(CleanHtml::rebuilt("<marquee>news</marquee>", own), QString("news"));
        QCOMPARE(CleanHtml::rebuilt("<h1>One</h1><h5>Five</h5>", own), QString("<h2>One</h2><h3>Five</h3>"));
        QCOMPARE(CleanHtml::rebuilt("<details><summary>More</summary>words</details>", own), QString("<p><b>More</b></p>words"));
        QCOMPARE(CleanHtml::rebuilt("a<br>b<br/>c<hr>", own), QString("a<br />b<br />c<hr />"));
        QCOMPARE(CleanHtml::rebuilt("<td colspan=2 rowspan=x width=9>", own), QString("<td colspan=\"2\">"));
        QCOMPARE(CleanHtml::rebuilt("before<style>p{color:red}</style>after", own), QString("beforeafter"));
        QCOMPARE(CleanHtml::rebuilt("<a href=\"file:///x\">words</a> <a href='https://a.b/?a=1&amp;b=2'>page</a>", own),
                 QString("words <a href=\"https://a.b/?a=1&amp;b=2\">page</a>"));
        QCOMPARE(CleanHtml::rebuilt("<img src='https://example.org/b.jpg' width=300>", [](const QString& at) { return at; }),
                 QString("<img src=\"https://example.org/b.jpg\" />"));
        QCOMPARE(CleanHtml::rebuilt("one <img src='https://example.org/b.jpg'>two", nullptr), QString("one two"));
        // A tag that is never closed is words, and what follows it is not lost
        QCOMPARE(CleanHtml::rebuilt("if a <b then \"c", own), QString("if a &lt;b then \"c"));
    }

    // A page can be long, and made to be slow.
    void aHugePageIsQuick()
    {
        QElapsedTimer clock;
        clock.start();
        (void)CleanHtml::rebuilt(QString("<a href=\"").repeated(40000), own);
        (void)CleanHtml::rebuilt(QString("<a b='").repeated(40000), own);
        (void)CleanHtml::rebuilt(QString("<").repeated(400000), own);
        (void)CleanHtml::rebuilt(QString("<svg>").repeated(40000), own);
        (void)CleanHtml::rebuilt(QString("<b ").repeated(40000), own);
        (void)CleanHtml::rebuilt(QString("<!--").repeated(100000), own);
        QVERIFY2(clock.elapsed() < 20000, qPrintable(QString::number(clock.elapsed())));
    }

    void onlyWebPagesOpen_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("opens");
        QTest::newRow("https") << "https://modrinth.com/mod/sodium?x=1#y" << true;
        QTest::newRow("http") << "http://example.org" << true;
        QTest::newRow("capitals") << "HTTPS://example.org/" << true;
        QTest::newRow("a program") << "file:///C:/Windows/System32/calc.exe" << false;
        QTest::newRow("another computer") << "file://192.0.2.1/share/a.exe" << false;
        QTest::newRow("a network path") << "\\\\192.0.2.1\\share" << false;
        QTest::newRow("a protocol handler") << "ms-msdt:/id PCWDiagnostic" << false;
        QTest::newRow("steam") << "steam://run/1" << false;
        QTest::newRow("script") << "javascript:alert(1)" << false;
        QTest::newRow("no host") << "https:///a" << false;
        QTest::newRow("nothing") << "" << false;
        QTest::newRow("words") << "example.org" << false;
    }

    void onlyWebPagesOpen()
    {
        QFETCH(QString, address);
        QFETCH(bool, opens);
        // Stand in for the browser and for everything else the system would start
        const QStringList schemes{ "https", "http", "file", "ms-msdt", "steam", "javascript" };
        for (const QString& scheme : schemes)
            QDesktopServices::setUrlHandler(scheme, this, "opened");
        m_opened.clear();
        const bool did = DesktopServices::openWeb(QUrl(address));
        for (const QString& scheme : schemes)
            QDesktopServices::unsetUrlHandler(scheme);
        QCOMPARE(did, opens);
        QCOMPARE(m_opened.size(), opens ? 1 : 0);
    }

    // The panel under the lists of the classic window shows what a mod says about itself.
    void aModsOwnWords_data() { nothingIsFetchedFromAnywhereElse_data(); }
    void aModsOwnWords()
    {
        QFETCH(QString, page);
        QCOMPARE(foreign(Asking(InfoFrame::renderColorCodes(page))), QStringList());
        QCOMPARE(foreign(Asking(InfoFrame::renderColorCodes(QStringLiteral("§") + page))), QStringList());
        InfoFrame frame;
        // once as it is, and once with more than fits
        for (const QString& text : { page, page + QString(400, QLatin1Char('x')) }) {
            frame.setWords(text, text);
            const auto* name = frame.findChild<QLabel*>("nameLabel");
            const auto* description = frame.findChild<QLabel*>("descriptionLabel");
            QVERIFY(name && description);
            QVERIFY(!name->openExternalLinks() && !description->openExternalLinks());
            QCOMPARE(foreign(Asking(name->text())), QStringList());
            QStringList rest = foreign(Asking(description->text()));
            rest.removeAll("#mod_desc");
            QCOMPARE(rest, QStringList());
        }
    }

    void aModsLinks()
    {
        QCOMPARE(InfoFrame::linkTo("https://example.org/a?b=1&c=2", "Mod"), QString("<a href=\"https://example.org/a?b=1&amp;c=2\">Mod</a>"));
        for (const char* other : { "", "file://192.0.2.1/share/a.exe", "ms-msdt:/id", "javascript:x", "example.org", "\\\\192.0.2.1\\a" })
            QCOMPARE(InfoFrame::linkTo(other, "Mod"), QString("Mod"));
        const Asking quoted(InfoFrame::linkTo("https://example.org/\"><img src=\"file://192.0.2.1/a.png\">", "Mod"));
        QCOMPARE(foreign(quoted), QStringList());
        QCOMPARE(quoted.toPlainText(), QString("Mod"));
        InfoFrame frame;
        frame.setWords("Forge has issues!", "Error: one\nWarning: two\n");
        QCOMPARE(Asking(frame.findChild<QLabel*>("descriptionLabel")->text()).toPlainText(), QString("Error: one\nWarning: two"));
        QCOMPARE(Asking(InfoFrame::renderColorCodes("a < b & §lbold§r\nnext")).toPlainText(), QString("a < b & bold\nnext"));
    }

    // Qt takes a text for HTML when it looks like it, unless the page says what it is. So every page has to say.
    void everyTextInAPageSaysWhatItIs()
    {
        static const QRegularExpression start(QStringLiteral("(?<![A-Za-z0-9_.])Text\\s*\\{"));
        static const QRegularExpression format(QStringLiteral("(?<![A-Za-z0-9_.])textFormat\\s*:"));
        int seen = 0;
        QDirIterator it(QStringLiteral(QML_SOURCE_DIR), { "*.qml" }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(file.readAll());
            for (auto at = start.globalMatch(text); at.hasNext();) {
                const QRegularExpressionMatch match = at.next();
                // What belongs to this one and not to something inside it
                QString own;
                int depth = 1;
                for (qsizetype i = match.capturedEnd(); i < text.size() && depth > 0; ++i) {
                    if (text.at(i) == QLatin1Char('{'))
                        ++depth;
                    else if (text.at(i) == QLatin1Char('}'))
                        --depth;
                    else if (depth == 1)
                        own.append(text.at(i));
                }
                ++seen;
                QVERIFY2(own.contains(format), qPrintable(QStringLiteral("%1: line %2").arg(file.fileName()).arg(text.left(match.capturedStart()).count('\n') + 1)));
            }
        }
        QVERIFY(seen > 5);
    }
};

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    CleanHtmlTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "CleanHtml_test.moc"
