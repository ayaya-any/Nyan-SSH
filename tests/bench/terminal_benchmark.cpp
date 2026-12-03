// Repeatable terminal performance baseline for Nyan SSH.
//
// Usage:
//   nyan_terminal_bench [--mb 8] [--chunk-kb 32] [--frames 120]

#include "term/TerminalScreen.h"
#include "core/SessionLogWriter.h"
#include "core/AppPaths.h"
#include "term/TerminalWidget.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <numeric>

using namespace nyan::term;

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QByteArray makeBenchmarkData(qint64 targetBytes, bool includeNeedle)
{
    QByteArray data;
    data.reserve(static_cast<int>(qMin<qint64>(targetBytes, 64LL * 1024 * 1024)));
    int line = 0;
    while (data.size() < targetBytes) {
        const int color = 16 + (line % 216);
        const QString text = QStringLiteral(
                                 "\x1b[38;5;%1mbench %2 \x1b[1;3%3m中文 terminal payload "
                                 "abcdefghijklmnopqrstuvwxyz 0123456789 %4\x1b[0m\r\n")
                                 .arg(color)
                                 .arg(line, 8, 10, QLatin1Char('0'))
                                 .arg(line % 7)
                                 .arg(includeNeedle && line % 10 == 0
                                          ? QStringLiteral("needle")
                                          : QStringLiteral("sample"));
        data.append(text.toUtf8());
        ++line;
    }
    return data;
}

double percentile(QVector<double> values, double percent)
{
    if (values.isEmpty())
        return 0.0;
    std::sort(values.begin(), values.end());
    const int index = qBound(0, static_cast<int>(std::ceil(percent / 100.0 * (values.size() - 1))),
                             values.size() - 1);
    return values.at(index);
}

void reportThroughput(const QString &name, qint64 bytes, double elapsedMs)
{
    const double seconds = qMax(0.001, elapsedMs / 1000.0);
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    out() << name << ": " << QString::number(elapsedMs, 'f', 2) << " ms, "
          << QString::number(mib / seconds, 'f', 2) << " MiB/s\n";
}

QImage renderWidgetFrame(QWidget &widget)
{
    QImage image(widget.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    widget.render(&painter);
    return image;
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Nyan SSH terminal benchmark"));

    qint64 totalBytes = 8LL * 1024 * 1024;
    int chunkBytes = 32 * 1024;
    int frameCount = 120;
    const QStringList args = app.arguments();
    for (int index = 1; index < args.size(); ++index) {
        const QString &arg = args.at(index);
        auto nextValue = [&]() -> QString {
            return index + 1 < args.size() ? args.at(++index) : QString();
        };
        if (arg == QStringLiteral("--mb"))
            totalBytes = qMax<qint64>(1, nextValue().toLongLong()) * 1024 * 1024;
        else if (arg == QStringLiteral("--chunk-kb"))
            chunkBytes = qMax(1, nextValue().toInt()) * 1024;
        else if (arg == QStringLiteral("--frames"))
            frameCount = qMax(10, nextValue().toInt());
    }

    const QByteArray data = makeBenchmarkData(totalBytes, false);
    const QByteArray searchData = makeBenchmarkData(4LL * 1024 * 1024, true);

    out() << "Nyan SSH terminal baseline\n";
    out() << "OS: " << QSysInfo::prettyProductName() << " | Qt " << qVersion()
          << " | threads=" << QThread::idealThreadCount() << "\n";
    out() << "Workload: " << QString::number(data.size() / (1024.0 * 1024.0), 'f', 2)
          << " MiB, chunk=" << chunkBytes << " bytes, frames=" << frameCount << "\n\n";

    // 1. Parser-only throughput.
    {
        TerminalScreen screen(120, 40);
        screen.setMaxScrollback(5000);
        QElapsedTimer timer;
        timer.start();
        for (int offset = 0; offset < data.size(); offset += chunkBytes) {
            screen.feed(data.mid(offset, chunkBytes));
        }
        reportThroughput(QStringLiteral("ANSI parser feed"), data.size(), timer.nsecsElapsed() / 1.0e6);
    }

    // 2. Widget feed path (parse + update scheduling, no explicit paint).
    {
        TerminalWidget terminal;
        terminal.resize(1200, 720);
        terminal.setScrollbackLimit(5000);
        terminal.setAttribute(Qt::WA_DontShowOnScreen, true);
        terminal.show();
        QCoreApplication::processEvents();
        QElapsedTimer timer;
        timer.start();
        for (int offset = 0; offset < data.size(); offset += chunkBytes)
            terminal.feed(data.mid(offset, chunkBytes));
        QCoreApplication::processEvents();
        reportThroughput(QStringLiteral("TerminalWidget feed"), data.size(),
                         timer.nsecsElapsed() / 1.0e6);
    }

    // 3. Full-screen paint throughput on a 40-row colored screen.
    {
        TerminalWidget terminal;
        terminal.resize(1200, 720);
        terminal.setScrollbackLimit(5000);
        terminal.setAttribute(Qt::WA_DontShowOnScreen, true);
        terminal.show();
        terminal.feed(data.right(qMin(data.size(), 512 * 1024)));
        QCoreApplication::processEvents();

        QVector<double> frameTimes;
        frameTimes.reserve(frameCount);
        QElapsedTimer timer;
        timer.start();
        for (int frame = 0; frame < frameCount; ++frame) {
            QElapsedTimer single;
            single.start();
            const QImage image = renderWidgetFrame(terminal);
            frameTimes.append(single.nsecsElapsed() / 1.0e6);
            Q_UNUSED(image);
        }
        const double elapsed = timer.nsecsElapsed() / 1.0e6;
        out() << "Full-screen paint: avg=" << QString::number(elapsed / frameCount, 'f', 2)
              << " ms, p95=" << QString::number(percentile(frameTimes, 95), 'f', 2)
              << " ms, " << QString::number(frameCount * 1000.0 / elapsed, 'f', 1) << " fps\n";
    }

    // 4. Search scan cost over a full scrollback buffer.
    {
        TerminalWidget terminal;
        terminal.resize(1200, 720);
        terminal.setScrollbackLimit(5000);
        terminal.setAttribute(Qt::WA_DontShowOnScreen, true);
        terminal.show();
        for (int offset = 0; offset < searchData.size(); offset += chunkBytes)
            terminal.feed(searchData.mid(offset, chunkBytes));
        QCoreApplication::processEvents();

        terminal.clearSearch();
        QElapsedTimer coldSearch;
        coldSearch.start();
        terminal.setSearchQuery(QStringLiteral("needle"));
        out() << "Search cold scan (cache build): "
              << QString::number(coldSearch.nsecsElapsed() / 1.0e6, 'f', 2) << " ms\n";

        const auto measureSearch = [&](const QString &query, const QString &label) {
            constexpr int queryCount = 20;
            QVector<double> queryTimes;
            queryTimes.reserve(queryCount);
            for (int iteration = 0; iteration < queryCount; ++iteration) {
                terminal.clearSearch();
                QElapsedTimer timer;
                timer.start();
                terminal.setSearchQuery(query);
                queryTimes.append(timer.nsecsElapsed() / 1.0e6);
            }
            out() << label << ": avg="
                  << QString::number(std::accumulate(queryTimes.cbegin(), queryTimes.cend(), 0.0)
                                         / queryTimes.size(),
                                     'f', 2)
                  << " ms, p95=" << QString::number(percentile(queryTimes, 95), 'f', 2)
                  << " ms/query\n";
        };
        measureSearch(QStringLiteral("needle"), QStringLiteral("Search scan (10% matching rows)"));
        measureSearch(QStringLiteral("payload"), QStringLiteral("Search scan (all rows)"));

        terminal.setSearchQuery(QStringLiteral("payload"));
        QCoreApplication::processEvents();
        QVector<double> searchPaintTimes;
        searchPaintTimes.reserve(30);
        for (int frame = 0; frame < 30; ++frame) {
            QElapsedTimer single;
            single.start();
            const QImage image = renderWidgetFrame(terminal);
            searchPaintTimes.append(single.nsecsElapsed() / 1.0e6);
            Q_UNUSED(image);
        }
        out() << "Search-active paint: avg="
              << QString::number(std::accumulate(searchPaintTimes.cbegin(), searchPaintTimes.cend(), 0.0)
                                     / searchPaintTimes.size(),
                                 'f', 2)
              << " ms, p95=" << QString::number(percentile(searchPaintTimes, 95), 'f', 2)
              << " ms\n";
    }

    // 5. Streaming feed + event-loop paint cadence.
    {
        class PaintCounter : public QObject {
        public:
            int count = 0;
        protected:
            bool eventFilter(QObject *watched, QEvent *event) override
            {
                if (event->type() == QEvent::Paint)
                    ++count;
                return QObject::eventFilter(watched, event);
            }
        };

        TerminalWidget terminal;
        terminal.resize(1200, 720);
        terminal.setScrollbackLimit(5000);
        terminal.setAttribute(Qt::WA_DontShowOnScreen, true);
        PaintCounter counter;
        terminal.installEventFilter(&counter);
        terminal.show();
        QCoreApplication::processEvents();

        const QByteArray streamData = data.left(qMin(data.size(), 1024 * 1024));
        constexpr int streamChunk = 8 * 1024;
        QElapsedTimer timer;
        timer.start();
        for (int offset = 0; offset < streamData.size(); offset += streamChunk) {
            terminal.feed(streamData.mid(offset, streamChunk));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }
        const double elapsed = timer.nsecsElapsed() / 1.0e6;
        out() << "Streaming feed+paint: " << QString::number(elapsed, 'f', 2)
              << " ms, "
              << QString::number((streamData.size() / (1024.0 * 1024.0)) / (elapsed / 1000.0),
                                 'f', 2)
              << " MiB/s, paints=" << counter.count << "\n";
    }

    // 6. Current logging pattern: write + flush for every chunk.
    {
        QTemporaryDir dir;
        QFile file(dir.filePath(QStringLiteral("benchmark.log")));
        if (file.open(QIODevice::WriteOnly)) {
            QElapsedTimer timer;
            timer.start();
            for (int offset = 0; offset < data.size(); offset += chunkBytes) {
                file.write(data.constData() + offset, qMin(chunkBytes, data.size() - offset));
                file.flush();
            }
            file.close();
            reportThroughput(QStringLiteral("Log write + flush/chunk"), data.size(),
                             timer.nsecsElapsed() / 1.0e6);
        }
    }

    // 7. Buffered session-log writer.
    {
        QTemporaryDir dir;
        nyan::SessionLogWriter writer;
        QString error;
        if (writer.open(dir.filePath(QStringLiteral("benchmark-buffered.log")), &error)) {
            QElapsedTimer timer;
            timer.start();
            for (int offset = 0; offset < data.size(); offset += chunkBytes) {
                writer.append(data.mid(offset, qMin(chunkBytes, data.size() - offset)), &error);
            }
            writer.close(&error);
            reportThroughput(QStringLiteral("Log buffered write"), data.size(),
                             timer.nsecsElapsed() / 1.0e6);
        }
    }
    // 8. Real application-data log path.
    {
        const QString logDir = nyan::AppPaths::logsDir();
        if (!QDir().mkpath(logDir)) {
            out() << "Log AppData: cannot create " << logDir << "\n";
        }
        const QString suffix = QStringLiteral("%1-%2.log")
                                   .arg(QCoreApplication::applicationPid())
                                   .arg(QDateTime::currentMSecsSinceEpoch());
        const QString flushPath = QDir(logDir).filePath(QStringLiteral("bench-flush-%1").arg(suffix));
        const QString bufferPath = QDir(logDir).filePath(QStringLiteral("bench-buffer-%1").arg(suffix));

        QFile flushFile(flushPath);
        if (flushFile.open(QIODevice::WriteOnly)) {
            QElapsedTimer timer;
            timer.start();
            for (int offset = 0; offset < data.size(); offset += chunkBytes) {
                flushFile.write(data.constData() + offset, qMin(chunkBytes, data.size() - offset));
                flushFile.flush();
            }
            flushFile.close();
            reportThroughput(QStringLiteral("Log flush/chunk (AppData)"), data.size(),
                             timer.nsecsElapsed() / 1.0e6);
        } else {
            out() << "Log flush/chunk (AppData): cannot open log file\n";
        }
        QFile::remove(flushPath);

        nyan::SessionLogWriter writer;
        QString error;
        if (writer.open(bufferPath, &error)) {
            QElapsedTimer timer;
            timer.start();
            for (int offset = 0; offset < data.size(); offset += chunkBytes)
                writer.append(data.mid(offset, qMin(chunkBytes, data.size() - offset)), &error);
            writer.close(&error);
            reportThroughput(QStringLiteral("Log buffered (AppData)"), data.size(),
                             timer.nsecsElapsed() / 1.0e6);
        } else {
            out() << "Log buffered (AppData): " << error << "\n";
        }
        QFile::remove(bufferPath);
    }
    out().flush();
    return 0;
}
