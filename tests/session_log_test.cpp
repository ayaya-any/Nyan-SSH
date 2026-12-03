#include "core/SessionLogWriter.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace nyan;

class SessionLogTests : public QObject {
    Q_OBJECT
private slots:
    void holdsSmallWritesUntilFlush()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("session.log"));

        SessionLogWriter writer(64 * 1024);
        QString error;
        QVERIFY2(writer.open(path, &error), qPrintable(error));
        QVERIFY(writer.append(QByteArrayLiteral("alpha"), &error));
        QCOMPARE(writer.bufferedBytes(), qint64(5));

        QFile before(path);
        QVERIFY(before.open(QIODevice::ReadOnly));
        QCOMPARE(before.readAll(), QByteArray());
        before.close();

        QVERIFY2(writer.flush(&error), qPrintable(error));
        QCOMPARE(writer.bufferedBytes(), qint64(0));
        QFile after(path);
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), QByteArrayLiteral("alpha"));
    }

    void autoWritesWhenBufferReachesThreshold()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("session.log"));

        SessionLogWriter writer(4);
        QString error;
        QVERIFY2(writer.open(path, &error), qPrintable(error));
        QVERIFY(writer.append(QByteArrayLiteral("abcd"), &error));
        QCOMPARE(writer.bufferedBytes(), qint64(0));
        writer.close(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArrayLiteral("abcd"));
    }

    void closeFlushesRemainingData()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("session.log"));

        SessionLogWriter writer;
        QString error;
        QVERIFY2(writer.open(path, &error), qPrintable(error));
        QVERIFY(writer.append(QByteArrayLiteral("pending"), &error));
        writer.close(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArrayLiteral("pending"));
    }

    void reportsOpenFailure()
    {
        SessionLogWriter writer;
        QString error;
        QVERIFY(!writer.open(QStringLiteral("Z:/nyan-missing-directory/session.log"), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!writer.isOpen());
    }
};

QTEST_MAIN(SessionLogTests)
#include "session_log_test.moc"
