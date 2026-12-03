#include "term/TerminalWidget.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QtTest>

using namespace nyan::term;

class PaintRegionProbe : public QObject {
public:
    bool sawPaint = false;
    QRegion lastRegion;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            sawPaint = true;
            lastRegion = static_cast<QPaintEvent *>(event)->region();
        }
        return QObject::eventFilter(watched, event);
    }
};

class TerminalRenderTests : public QObject {
    Q_OBJECT
private slots:
    void cursorBlinkUsesPartialRepaint()
    {
        TerminalWidget terminal;
        terminal.resize(800, 480);
        terminal.show();
        terminal.activateWindow();
        terminal.setFocus();
        QVERIFY(QTest::qWaitForWindowExposed(&terminal));
        QTest::qWait(80);

        PaintRegionProbe probe;
        terminal.installEventFilter(&probe);
        QTRY_VERIFY_WITH_TIMEOUT(probe.sawPaint, 2500);
        QVERIFY(probe.lastRegion != QRegion(terminal.rect()));
        const QRect painted = probe.lastRegion.boundingRect();
        QVERIFY2(painted.width() < terminal.width() / 2,
                 qPrintable(QStringLiteral("paint width=%1").arg(painted.width())));
        QVERIFY2(painted.height() < terminal.height() / 2,
                 qPrintable(QStringLiteral("paint height=%1").arg(painted.height())));
    }

    void outputUsesPartialRepaint()
    {
        TerminalWidget terminal;
        terminal.resize(800, 480);
        terminal.show();
        QVERIFY(QTest::qWaitForWindowExposed(&terminal));
        QTest::qWait(80);
        terminal.feed(QByteArrayLiteral("seed\r\n"));
        QTest::qWait(80);

        PaintRegionProbe probe;
        terminal.installEventFilter(&probe);
        terminal.feed(QByteArrayLiteral("hello\r\n"));
        QTRY_VERIFY_WITH_TIMEOUT(probe.sawPaint, 2500);
        QVERIFY(probe.lastRegion != QRegion(terminal.rect()));
        const QRect painted = probe.lastRegion.boundingRect();
        QVERIFY2(painted.height() < terminal.height() / 2,
                 qPrintable(QStringLiteral("paint height=%1").arg(painted.height())));
    }
};

QTEST_MAIN(TerminalRenderTests)
#include "terminal_render_test.moc"
