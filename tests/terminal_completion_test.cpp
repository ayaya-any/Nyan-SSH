#include "term/TerminalWidget.h"

#include <QApplication>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

using namespace nyan::term;

class TerminalCompletionTests : public QObject {
    Q_OBJECT
private slots:
    void init()
    {
        QVERIFY(QApplication::instance() != nullptr);
    }

    void tabOpensAndAcceptsCompletionWithoutExecuting()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git"), QStringLiteral("grep")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ g"));

        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QVERIFY(popup);
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(inputSpy.count(), 0);

        QTest::keyClick(&terminal, Qt::Key_Tab);
        QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(inputSpy.count(), 1);
        const QByteArray firstInput = inputSpy.at(0).at(0).toByteArray();
        QCOMPARE(firstInput, QByteArrayLiteral("\x7fgit "));
        QVERIFY(!firstInput.contains('\r'));
    }

    void downAndEnterAcceptTheSelectedCandidate()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git"), QStringLiteral("grep")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ g"));

        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        QTRY_VERIFY(popup && popup->isVisible());
        QTest::keyClick(&terminal, Qt::Key_Down);

        QTest::keyClick(&terminal, Qt::Key_Return);
        QTRY_VERIFY(!popup->isVisible());
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\x7fgrep "));
    }

    void tabFallsBackToRemoteWhenNoCandidateExists()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ zzz"));

        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\t"));
        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QVERIFY(!popup || !popup->isVisible());
    }

    void alternateScreenDisablesCompletion()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("\x1b[?1049hnyan@host:~$ gi"));

        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\t"));
    }

    void argumentsKeepNativeShellCompletion()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ git st"));

        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\t"));
    }

    void trailingSpaceKeepsNativeShellCompletion()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ git "));

        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Tab);
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\t"));
    }

    void popupOpensAutomaticallyAfterTwoCharacters()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git"), QStringLiteral("grep")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ gi"));

        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QTRY_VERIFY(popup && popup->isVisible());
        QTest::keyClick(&terminal, Qt::Key_Escape);
        QTRY_VERIFY(!popup->isVisible());
    }

    void ctrlSpaceOpensThePopupManually()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ g"));

        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QSignalSpy inputSpy(&terminal, &TerminalWidget::inputData);
        QTest::keyClick(&terminal, Qt::Key_Space, Qt::ControlModifier);
        QTRY_VERIFY(popup && popup->isVisible());
        QCOMPARE(inputSpy.count(), 0);
    }

    void executedCommandEntersSessionHistory()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("docker")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ git status"));
        QTest::keyClick(&terminal, Qt::Key_Return);
        terminal.feed(QByteArrayLiteral("\r\nnyan@host:~$ gi"));

        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QTRY_VERIFY(popup && popup->isVisible());
        QVERIFY(popup->count() >= 1);
        QCOMPARE(popup->item(0)->data(Qt::UserRole).toString(), QStringLiteral("git"));
    }

    void exactCommandDoesNotAutoOpenPopup()
    {
        TerminalWidget terminal;
        terminal.setCompletionCommands({QStringLiteral("git")});
        terminal.resize(800, 480);
        terminal.show();
        terminal.setFocus();
        QTest::qWait(20);
        terminal.feed(QByteArrayLiteral("nyan@host:~$ git"));

        auto *popup = terminal.findChild<QListWidget *>(QStringLiteral("commandCompletionPopup"));
        QTest::qWait(80);
        QVERIFY(!popup || !popup->isVisible());
    }

    void tabAndBacktabNeverLeaveTheTerminal()
    {
        QWidget window;
        auto *layout = new QVBoxLayout(&window);
        auto *button = new QPushButton(QStringLiteral("focusable"), &window);
        auto *terminal = new TerminalWidget(&window);
        terminal->setCompletionCommands({QStringLiteral("git")});
        layout->addWidget(button);
        layout->addWidget(terminal);
        window.resize(800, 520);
        window.show();
        terminal->setFocus();
        QTest::qWait(20);
        terminal->feed(QByteArrayLiteral("nyan@host:~$ zzz"));

        QSignalSpy inputSpy(terminal, &TerminalWidget::inputData);
        QTest::keyClick(terminal, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), terminal);
        QCOMPARE(inputSpy.count(), 1);
        QCOMPARE(inputSpy.at(0).at(0).toByteArray(), QByteArrayLiteral("\t"));

        QTest::keyClick(terminal, Qt::Key_Backtab);
        QCOMPARE(QApplication::focusWidget(), terminal);
        QCOMPARE(inputSpy.count(), 2);
        QCOMPARE(inputSpy.at(1).at(0).toByteArray(), QByteArrayLiteral("\x1b[Z"));
    }
};

QTEST_MAIN(TerminalCompletionTests)
#include "terminal_completion_test.moc"
