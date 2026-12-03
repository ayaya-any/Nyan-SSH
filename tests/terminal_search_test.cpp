#include "term/TerminalWidget.h"

#include <QApplication>
#include <QtTest>

using namespace nyan::term;

class TerminalSearchTests : public QObject {
    Q_OBJECT
private slots:
    void findsAllVisibleAndScrollbackMatches()
    {
        TerminalWidget terminal;
        terminal.resize(800, 480);
        terminal.show();
        terminal.feed(QByteArrayLiteral("alpha one\r\nalpha two\r\nno match\r\nalpha three\r\n"));

        QSignalSpy spy(&terminal, &TerminalWidget::searchResultsChanged);
        terminal.setSearchQuery(QStringLiteral("alpha"));
        QCOMPARE(terminal.searchResultCount(), 3);
        QCOMPARE(terminal.currentSearchResult(), 0);
        QVERIFY(spy.count() >= 1);

        QVERIFY(terminal.findNextSearchResult(false));
        QCOMPARE(terminal.currentSearchResult(), 1);
        QVERIFY(terminal.findNextSearchResult(false));
        QCOMPARE(terminal.currentSearchResult(), 2);
        QVERIFY(terminal.findNextSearchResult(false));
        QCOMPARE(terminal.currentSearchResult(), 0);
        QVERIFY(terminal.findNextSearchResult(true));
        QCOMPARE(terminal.currentSearchResult(), 2);

        terminal.setSearchQuery(QStringLiteral("ALPHA"));
        QCOMPARE(terminal.searchResultCount(), 3);
        terminal.clearSearch();
        QCOMPARE(terminal.searchResultCount(), 0);
        QCOMPARE(terminal.currentSearchResult(), -1);
    }

    void queryWithoutMatchesIsReported()
    {
        TerminalWidget terminal;
        terminal.feed(QByteArrayLiteral("hello world\r\n"));
        terminal.setSearchQuery(QStringLiteral("missing"));
        QCOMPARE(terminal.searchResultCount(), 0);
        QCOMPARE(terminal.currentSearchResult(), -1);
        QVERIFY(!terminal.findNextSearchResult(false));
    }

    void unicodeMatchesAcrossWideAndSurrogateCells()
    {
        TerminalWidget terminal;
        terminal.resize(800, 480);
        terminal.show();
        terminal.feed(QStringLiteral("前缀 中文 alpha 中文 😀\r\n第二行 😀 结束\r\n").toUtf8());

        terminal.setSearchQuery(QStringLiteral("中文"));
        QCOMPARE(terminal.searchResultCount(), 2);
        terminal.setSearchQuery(QStringLiteral("😀"));
        QCOMPARE(terminal.searchResultCount(), 2);
    }

    void searchCacheInvalidatedByOutput()
    {
        TerminalWidget terminal;
        terminal.resize(800, 480);
        terminal.show();
        terminal.feed(QByteArrayLiteral("alpha\r\n"));
        terminal.setSearchQuery(QStringLiteral("alpha"));
        QCOMPARE(terminal.searchResultCount(), 1);

        terminal.feed(QByteArrayLiteral("alpha again\r\n"));
        QTRY_COMPARE_WITH_TIMEOUT(terminal.searchResultCount(), 2, 1000);
    }

    void multipleMatchesOnOneRow()
    {
        TerminalWidget terminal;
        terminal.feed(QByteArrayLiteral("alpha alpha alpha\r\nalpha\r\n"));
        terminal.setSearchQuery(QStringLiteral("alpha"));
        QCOMPARE(terminal.searchResultCount(), 4);
        QVERIFY(terminal.findNextSearchResult(false));
        QCOMPARE(terminal.currentSearchResult(), 1);
    }

    void searchCacheTracksScreenEdits()
    {
        TerminalWidget terminal;
        terminal.feed(QByteArrayLiteral("alpha\r\nbeta\r\n"));
        terminal.setSearchQuery(QStringLiteral("alpha"));
        QCOMPARE(terminal.searchResultCount(), 1);

        terminal.feed(QByteArrayLiteral("\x1b[2J\x1b[H"));
        QTRY_COMPARE_WITH_TIMEOUT(terminal.searchResultCount(), 0, 1000);

        terminal.feed(QByteArrayLiteral("alpha again\r\n"));
        QTRY_COMPARE_WITH_TIMEOUT(terminal.searchResultCount(), 1, 1000);
    }
};

QTEST_MAIN(TerminalSearchTests)
#include "terminal_search_test.moc"
