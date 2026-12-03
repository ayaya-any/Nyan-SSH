#include "ui/RemoteFileModel.h"

#include <QApplication>
#include <QDateTime>
#include <QtTest>

using namespace nyan;
using namespace nyan::ui;

namespace {

SftpEntry entry(const QString &name, bool directory = false, bool symlink = false)
{
    SftpEntry value;
    value.name = name;
    value.path = QStringLiteral("/") + name;
    value.isDirectory = directory;
    value.isSymlink = symlink;
    value.mode = directory ? 0755 : 0644;
    return value;
}

} // namespace

class RemoteFileModelTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { Q_INIT_RESOURCE(resources); }
    void sortsFiltersAndCachesDisplayText()
    {
        RemoteFileModel model;
        QVector<SftpEntry> values = {
            entry(QStringLiteral("photo.PNG")),
            entry(QStringLiteral("notes.txt")),
            entry(QStringLiteral("zeta"), true),
            entry(QStringLiteral(".hidden")),
            entry(QStringLiteral("link"), false, true),
        };
        values[1].size = 0;
        model.setEntries(values);

        QCOMPARE(model.entryCount(), 5);
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.entryAt(0).name, QStringLiteral("zeta"));
        QCOMPARE(model.entryAt(1).name, QStringLiteral("link"));
        QCOMPARE(model.entryAt(2).name, QStringLiteral("notes.txt"));
        QCOMPARE(model.entryAt(3).name, QStringLiteral("photo.PNG"));

        QCOMPARE(RemoteFileModel::iconKindForEntry(entry(QStringLiteral("folder"), true)), QStringLiteral("folder"));
        QCOMPARE(model.iconKindForName(QStringLiteral("photo.PNG")), QStringLiteral("image"));
        QCOMPARE(model.iconKindForName(QStringLiteral("notes.txt")), QStringLiteral("file-text"));
        QCOMPARE(model.iconKindForName(QStringLiteral("archive.bin")), QStringLiteral("file"));

        const QModelIndex notes = model.index(2, RemoteFileModel::SizeColumn);
        QCOMPARE(notes.data(Qt::DisplayRole).toString(), QStringLiteral("0 B"));
        const QModelIndex notesName = model.index(2, RemoteFileModel::NameColumn);
        QCOMPARE(notesName.data(Qt::DisplayRole).toString(), QStringLiteral("notes.txt"));
        QVERIFY(!notesName.data(Qt::DecorationRole).isNull());

        QVERIFY(model.containsName(QStringLiteral(".hidden")));
        QVERIFY(!model.containsName(QStringLiteral("missing")));

        model.setShowHidden(true);
        QCOMPARE(model.rowCount(), 5);
    }

    void sortsByPermissionKey()
    {
        RemoteFileModel model;
        QVector<SftpEntry> values = {
            entry(QStringLiteral("symlink"), false, true),
            entry(QStringLiteral("readme"), false, false),
            entry(QStringLiteral("dir"), true, false),
            entry(QStringLiteral("private"), false, false),
        };
        values[0].mode = 0777;
        values[1].mode = 0644;
        values[2].mode = 0755;
        values[3].mode = 0600;
        model.setEntries(values);
        model.sort(RemoteFileModel::PermissionColumn, Qt::AscendingOrder);
        QCOMPARE(model.entryAt(0).name, QStringLiteral("dir"));
        QCOMPARE(model.entryAt(1).name, QStringLiteral("private"));
        QCOMPARE(model.entryAt(2).name, QStringLiteral("readme"));
        QCOMPARE(model.entryAt(3).name, QStringLiteral("symlink"));
    }

    void trustsAlreadySortedListing()
    {
        RemoteFileModel model;
        QVector<SftpEntry> values = {
            entry(QStringLiteral("dir"), true),
            entry(QStringLiteral("alpha.txt")),
            entry(QStringLiteral("beta.txt")),
        };
        model.setEntries(values, true);
        QCOMPARE(model.entryAt(0).name, QStringLiteral("dir"));
        QCOMPARE(model.entryAt(1).name, QStringLiteral("alpha.txt"));
        QCOMPARE(model.entryAt(2).name, QStringLiteral("beta.txt"));
    }

    void sortsByCachedColumns()
    {
        RemoteFileModel model;
        QVector<SftpEntry> values = {
            entry(QStringLiteral("large.bin")),
            entry(QStringLiteral("small.bin")),
            entry(QStringLiteral("medium.bin")),
        };
        values[0].size = 300;
        values[1].size = 100;
        values[2].size = 200;
        values[2].modified = QDateTime::fromSecsSinceEpoch(2000);
        values[1].modified = QDateTime::fromSecsSinceEpoch(1000);
        values[0].modified = QDateTime::fromSecsSinceEpoch(3000);
        model.setEntries(values);

        model.sort(RemoteFileModel::SizeColumn, Qt::AscendingOrder);
        QCOMPARE(model.index(0, RemoteFileModel::NameColumn).data().toString(),
                 QStringLiteral("small.bin"));
        QCOMPARE(model.index(1, RemoteFileModel::NameColumn).data().toString(),
                 QStringLiteral("medium.bin"));
        QCOMPARE(model.index(2, RemoteFileModel::NameColumn).data().toString(),
                 QStringLiteral("large.bin"));

        model.sort(RemoteFileModel::ModifiedColumn, Qt::AscendingOrder);
        QCOMPARE(model.index(0, RemoteFileModel::NameColumn).data().toString(),
                 QStringLiteral("small.bin"));
        QCOMPARE(model.index(2, RemoteFileModel::NameColumn).data().toString(),
                 QStringLiteral("large.bin"));
    }
};

QTEST_MAIN(RemoteFileModelTests)
#include "remote_file_model_test.moc"
