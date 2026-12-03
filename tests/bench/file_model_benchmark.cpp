// Repeatable benchmark for the cached remote-file table model.
// Usage: nyan_file_model_bench [--entries 10000]

#include "ui/RemoteFileModel.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QTextStream>
#include <QVector>

#include <algorithm>

using namespace nyan;
using namespace nyan::ui;

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

QVector<SftpEntry> makeEntries(int count)
{
    QVector<SftpEntry> entries;
    entries.reserve(count);
    const QStringList suffixes = {QStringLiteral("txt"), QStringLiteral("png"),
                                  QStringLiteral("bin"), QStringLiteral("log")};
    for (int index = 0; index < count; ++index) {
        SftpEntry entry;
        entry.name = (index % 17 == 0 ? QStringLiteral(".hidden_%1").arg(index)
                                      : QStringLiteral("entry_%1.%2")
                                            .arg(index, 8, 10, QLatin1Char('0'))
                                            .arg(suffixes.at(index % suffixes.size())));
        entry.path = QStringLiteral("/bench/") + entry.name;
        entry.isDirectory = index % 37 == 0;
        entry.isSymlink = index % 101 == 0;
        entry.mode = entry.isDirectory ? 0755 : 0644;
        entry.size = static_cast<qint64>(index) * 4096;
        entry.modified = QDateTime::fromSecsSinceEpoch(1700000000LL + index);
        entries.append(entry);
    }
    return entries;
}

void runCase(int count)
{
    const QVector<SftpEntry> entries = makeEntries(count);
    RemoteFileModel model;
    QElapsedTimer timer;

    timer.start();
    model.setEntries(entries);
    const double loadMs = timer.nsecsElapsed() / 1.0e6;

    timer.restart();
    model.sort(RemoteFileModel::SizeColumn, Qt::DescendingOrder);
    const double sortMs = timer.nsecsElapsed() / 1.0e6;

    timer.restart();
    model.sort(RemoteFileModel::PermissionColumn, Qt::AscendingOrder);
    const double permissionSortMs = timer.nsecsElapsed() / 1.0e6;

    timer.restart();
    model.setShowHidden(true);
    const double hiddenMs = timer.nsecsElapsed() / 1.0e6;

    timer.restart();
    qint64 checksum = 0;
    for (int row = 0; row < qMin(2000, model.rowCount()); ++row) {
        const QModelIndex name = model.index(row, RemoteFileModel::NameColumn);
        checksum += name.data(Qt::DisplayRole).toString().size();
        checksum += name.data(Qt::DecorationRole).isNull() ? 0 : 1;
        checksum += model.index(row, RemoteFileModel::SizeColumn).data().toString().size();
    }
    const double dataMs = timer.nsecsElapsed() / 1.0e6;

    QVector<SftpEntry> preSorted = entries;
    std::sort(preSorted.begin(), preSorted.end(), [](const SftpEntry &a, const SftpEntry &b) {
        if (a.isDirectory != b.isDirectory)
            return a.isDirectory;
        return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    });
    RemoteFileModel sortedModel;
    timer.restart();
    sortedModel.setEntries(preSorted, true);
    const double preSortedLoadMs = timer.nsecsElapsed() / 1.0e6;

    out() << QStringLiteral("%1 entries: load=%2 ms, pre-sorted load=%3 ms, sort=%4 ms, "
                            "permission sort=%5 ms, show-hidden=%6 ms, "
                            "2000 data calls=%7 ms (checksum=%8)\n")
                 .arg(count)
                 .arg(loadMs, 0, 'f', 2)
                 .arg(preSortedLoadMs, 0, 'f', 2)
                 .arg(sortMs, 0, 'f', 2)
                 .arg(permissionSortMs, 0, 'f', 2)
                 .arg(hiddenMs, 0, 'f', 2)
                 .arg(dataMs, 0, 'f', 2)
                 .arg(checksum);
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Nyan SSH file model benchmark"));
    int count = 10000;
    const QStringList arguments = app.arguments();
    for (int index = 1; index + 1 < arguments.size(); ++index) {
        if (arguments.at(index) == QStringLiteral("--entries"))
            count = qMax(1, arguments.at(index + 1).toInt());
    }

    out() << "Nyan SSH file model benchmark | Qt " << qVersion() << "\n";
    runCase(count);
    runCase(count * 5);
    out().flush();
    return 0;
}
