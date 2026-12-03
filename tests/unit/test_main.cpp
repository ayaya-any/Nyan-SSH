#include "core/HostKeyStore.h"
#include "core/AppSettings.h"
#include "core/SecretStore.h"
#include "core/SessionProfile.h"
#include "core/SessionStore.h"
#include "core/SftpTypes.h"
#include "core/SocketWakeup.h"
#include "core/SshConfigFile.h"
#include "term/TerminalScreen.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace nyan;
using namespace nyan::term;

class CoreTests : public QObject {
    Q_OBJECT
private slots:
    void secretStoreRoundTrip()
    {
        if (!SecretStore::available())
            QSKIP("DPAPI unavailable on this platform");
        const QString plain = QStringLiteral("猫猫密码 nyaa-123");
        const QString blob = SecretStore::protect(plain);
        QVERIFY(!blob.isEmpty());
        QCOMPARE(SecretStore::unprotect(blob), plain);
        QVERIFY(SecretStore::unprotect(QStringLiteral("not-base64")).isEmpty());
    }

    void profilePersistsOnlyRememberedPassword()
    {
        SessionProfile profile;
        profile.name = QStringLiteral("测试");
        profile.host = QStringLiteral("example.com");
        profile.port = 2222;
        profile.username = QStringLiteral("nyan");
        profile.setPassword(QStringLiteral("secret"), true);
        profile.autoLogin = true;
        profile.keepAliveSeconds = 120;

        const QJsonObject object = profile.toJson();
        QVERIFY(!object.value(QStringLiteral("password")).toString().isEmpty());

        SessionProfile restored = SessionProfile::fromJson(object);
        QCOMPARE(restored.password(), QStringLiteral("secret"));
        QCOMPARE(restored.displayName(), QStringLiteral("测试"));
        QCOMPARE(restored.port, quint16(2222));
        QCOMPARE(restored.keepAliveSeconds, 120);

        profile.setPassword(QStringLiteral("not-persisted"), false);
        QVERIFY(profile.toJson().value(QStringLiteral("password")).toString().isEmpty());
        QCOMPARE(profile.password(), QStringLiteral("not-persisted"));
    }

    void appearanceSettingsRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("settings.ini"));

        AppSettings settings(path);
        settings.windowOpacity = 72;
        settings.backgroundImage = QStringLiteral("C:\\wallpaper.png");
        settings.sidebarCollapsed = true;
        settings.autoReconnect = false;
        settings.maxReconnectAttempts = 9;
        settings.keepAliveSeconds = 120;
        settings.autoSessionLog = true;
        settings.save();

        AppSettings loaded(path);
        loaded.load();
        QCOMPARE(loaded.windowOpacity, 72);
        QCOMPARE(loaded.backgroundImage, QStringLiteral("C:\\wallpaper.png"));
        QCOMPARE(loaded.sidebarCollapsed, true);
        QCOMPARE(loaded.autoReconnect, false);
        QCOMPARE(loaded.maxReconnectAttempts, 9);
        QCOMPARE(loaded.keepAliveSeconds, 120);
        QCOMPARE(loaded.autoSessionLog, true);

        settings.windowOpacity = 10;
        settings.save();
        loaded.load();
        QCOMPARE(loaded.windowOpacity, 55);
    }

    void authTypesRoundTrip()
    {
        for (const AuthType type : {AuthType::Password, AuthType::PublicKey,
                                    AuthType::KeyboardInteractive, AuthType::Agent}) {
            SessionProfile profile;
            profile.host = QStringLiteral("example.com");
            profile.username = QStringLiteral("nyan");
            profile.auth = type;
            const SessionProfile restored = SessionProfile::fromJson(profile.toJson());
            QVERIFY(restored.auth == type);
        }
    }

    void sshConfigImport()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("conf.d")));

        QFile extra(dir.filePath(QStringLiteral("conf.d/extra.conf")));
        QVERIFY(extra.open(QIODevice::WriteOnly | QIODevice::Text));
        extra.write("Host staging\n"
                    "  HostName staging.example.com\n"
                    "  User baseuser\n"
                    "Host prod\n"
                    "  HostName 10.0.0.10\n"
                    "  User deploy\n"
                    "  Port 2222\n");
        extra.close();

        QFile config(dir.filePath(QStringLiteral("config")));
        QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Text));
        config.write("ServerAliveInterval 45\n"
                     "Host prod\n"
                     "  HostName 10.0.0.10\n"
                     "  User deploy\n"
                     "  Port 2222\n"
                     "  IdentityFile ~/.ssh/id_ed25519\n"
                     "Host *.internal !blocked\n"
                     "  HostName wildcard.internal\n"
                     "Include conf.d/*.conf\n");
        config.close();

        QString error;
        const QVector<SshConfigHost> hosts = SshConfigFile::parse(config.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(hosts.size(), 2);

        const SshConfigHost &prod = hosts.first();
        QCOMPARE(prod.hostName, QStringLiteral("10.0.0.10"));
        QCOMPARE(prod.user, QStringLiteral("deploy"));
        QCOMPARE(prod.port, quint16(2222));
        QCOMPARE(prod.keepAliveSeconds, 45);
        QCOMPARE(prod.identityFile,
                 QDir::homePath() + QStringLiteral("/.ssh/id_ed25519"));

        const SshConfigHost &staging = hosts.last();
        QCOMPARE(staging.hostName, QStringLiteral("staging.example.com"));
        QCOMPARE(staging.user, QStringLiteral("baseuser"));
    }

    void storeRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("sessions.json"));

        SessionStore store(path);
        SessionProfile profile;
        profile.host = QStringLiteral("127.0.0.1");
        profile.username = QStringLiteral("nyan");
        profile.name = QStringLiteral("本地");
        store.upsert(profile);
        QString error;
        QVERIFY2(store.save(&error), qPrintable(error));

        SessionStore loaded(path);
        QVERIFY2(loaded.load(&error), qPrintable(error));
        QCOMPARE(loaded.profiles().size(), 1);
        QCOMPARE(loaded.profiles().first().host, QStringLiteral("127.0.0.1"));
        QCOMPARE(loaded.profiles().first().id, profile.id);
    }

    void storeWritesSnapshotToExplicitPath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("snapshot.json"));

        SessionStore source;
        SessionProfile profile;
        profile.host = QStringLiteral("snapshot.example.com");
        profile.username = QStringLiteral("writer");
        source.upsert(profile);

        QString error;
        QVERIFY2(SessionStore::writeSnapshot(path, source.profiles(), &error), qPrintable(error));

        SessionStore loaded(path);
        QVERIFY2(loaded.load(&error), qPrintable(error));
        QCOMPARE(loaded.profiles().size(), 1);
        QCOMPARE(loaded.profiles().first().host, QStringLiteral("snapshot.example.com"));
        QCOMPARE(loaded.profiles().first().id, profile.id);
    }

    void storeRevisionTracksMutations()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        SessionStore store(dir.filePath(QStringLiteral("revision.json")));
        const quint64 initial = store.revision();

        SessionProfile profile;
        profile.host = QStringLiteral("revision.example.com");
        profile.username = QStringLiteral("nyan");
        store.upsert(profile);
        const quint64 afterUpsert = store.revision();
        QVERIFY(afterUpsert > initial);

        store.touch(profile.id);
        const quint64 afterTouch = store.revision();
        QVERIFY(afterTouch > afterUpsert);

        QVERIFY(store.remove(profile.id));
        const quint64 afterRemove = store.revision();
        QVERIFY(afterRemove > afterTouch);

        store.setProfiles({profile});
        QVERIFY(store.revision() > afterRemove);
    }

    void hostKeyStoreRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("known_hosts.json"));
        HostKeyStore store(path);
        store.trust(QStringLiteral("Example.COM"), 2222, QStringLiteral("ssh-ed25519"),
                    QStringLiteral("SHA256:abc"));
        QString error;
        QVERIFY2(store.save(&error), qPrintable(error));

        HostKeyStore loaded(path);
        QVERIFY2(loaded.load(&error), qPrintable(error));
        const auto lookup = loaded.lookup(QStringLiteral("example.com"), 2222, QStringLiteral("SHA256:abc"));
        QVERIFY(lookup.known);
        QVERIFY(lookup.matches);
        QVERIFY(!loaded.lookup(QStringLiteral("example.com"), 22, QStringLiteral("SHA256:abc")).known);
    }

    void remotePaths()
    {
        QCOMPARE(normalizeRemotePath(QStringLiteral("/a/./b/../c")), QStringLiteral("/a/c"));
        QCOMPARE(joinRemotePath(QStringLiteral("/home/nyan"), QStringLiteral("x")),
                 QStringLiteral("/home/nyan/x"));
        QCOMPARE(parentRemotePath(QStringLiteral("/home/nyan/x")), QStringLiteral("/home/nyan"));
        QCOMPARE(parentRemotePath(QStringLiteral("/")), QStringLiteral("/"));
        QCOMPARE(normalizeRemotePath(QStringLiteral("//a///b/")), QStringLiteral("/a/b"));
    }

    void screenBasicText()
    {
        TerminalScreen screen(20, 6);
        screen.feed("hello\r\nworld");
        QCOMPARE(screen.lineText(0), QStringLiteral("hello"));
        QCOMPARE(screen.lineText(1), QStringLiteral("world"));
        QCOMPARE(screen.cursorRow(), 1);
        QCOMPARE(screen.cursorCol(), 5);
    }

    void screenSgrColors()
    {
        TerminalScreen screen(20, 4);
        screen.feed("\x1b[1;31mred\x1b[0m plain\x1b[38;5;196mX\x1b[48;2;10;20;30mY");
        const int top = screen.screenTop();
        QCOMPARE(screen.cellAt(top, 0).fg, 1u);
        QVERIFY(screen.cellAt(top, 0).flags & Bold);
        QCOMPARE(screen.cellAt(top, 4).fg, DefaultColor);
        QCOMPARE(screen.cellAt(top, 9).fg, 196u);
        const Cell &y = screen.cellAt(top, 10);
        QCOMPARE(y.fg, 196u);
        QCOMPARE(y.bg, RgbColorFlag | (10u << 16) | (20u << 8) | 30u);
    }

    void screenEraseAndCursor()
    {
        TerminalScreen screen(10, 4);
        screen.feed("abcdef\x1b[2J\x1b[Hxy");
        QCOMPARE(screen.lineText(0), QStringLiteral("xy"));
        QCOMPARE(screen.cursorRow(), 0);
        QCOMPARE(screen.cursorCol(), 2);
        screen.feed("\x1b[3;4HZ");
        QCOMPARE(screen.lineText(2), QStringLiteral("   Z"));
    }

    void screenScrollback()
    {
        TerminalScreen screen(20, 4);
        screen.setMaxScrollback(100);
        for (int i = 0; i < 10; ++i)
            screen.feed(QStringLiteral("line %1\r\n").arg(i).toUtf8());
        QCOMPARE(screen.rows(), 4);
        QCOMPARE(screen.scrollbackLines(), 7);
        QCOMPARE(screen.lineText(screen.totalLines() - 2), QStringLiteral("line 9"));
        QCOMPARE(screen.lineText(screen.totalLines() - 3), QStringLiteral("line 8"));
    }

    void screenWideCharacters()
    {
        TerminalScreen screen(10, 4);
        screen.feed(QStringLiteral("猫a").toUtf8());
        const int top = screen.screenTop();
        QCOMPARE(screen.cellAt(top, 0).ch, char32_t(0x732B));
        QCOMPARE(screen.cellAt(top, 0).width, quint8(2));
        QCOMPARE(screen.cellAt(top, 1).width, quint8(0));
        QCOMPARE(screen.cellAt(top, 2).ch, char32_t(U'a'));
        QCOMPARE(screen.cursorCol(), 3);
    }

    void screenAlternateBuffer()
    {
        TerminalScreen screen(20, 5);
        screen.feed("primary");
        screen.feed("\x1b[?1049h");
        QVERIFY(screen.isAltScreen());
        screen.feed("alternate");
        QCOMPARE(screen.lineText(0), QStringLiteral("alternate"));
        screen.feed("\x1b[?1049l");
        QVERIFY(!screen.isAltScreen());
        QCOMPARE(screen.lineText(0), QStringLiteral("primary"));
        QCOMPARE(screen.cursorCol(), 7);
    }

    void screenTitleAndResponses()
    {
        TerminalScreen screen(20, 5);
        screen.feed("\x1b]0;nyan@test\x07");
        QString title;
        QVERIFY(screen.takeTitleChanged(&title));
        QCOMPARE(title, QStringLiteral("nyan@test"));
        screen.feed("\x1b[6n");
        QCOMPARE(screen.takeResponse(), QByteArray("\x1b[1;1R"));
        screen.feed("abc\x1b[6n");
        QCOMPARE(screen.takeResponse(), QByteArray("\x1b[1;4R"));
    }

    void screenWrap()
    {
        TerminalScreen screen(5, 3);
        screen.feed("abcdef");
        QCOMPARE(screen.lineText(0), QStringLiteral("abcde"));
        QCOMPARE(screen.lineText(1), QStringLiteral("f"));
        QCOMPARE(screen.cursorRow(), 1);
        QCOMPARE(screen.cursorCol(), 1);
    }

    void screenInsertDeleteLines()
    {
        TerminalScreen screen(10, 6);
        screen.feed("one\r\ntwo\r\nthree\r\nfour\r\nfive");
        screen.feed("\x1b[2;1H\x1b[L");
        QCOMPARE(screen.lineText(1), QString());
        QCOMPARE(screen.lineText(2), QStringLiteral("two"));
        QCOMPARE(screen.lineText(5), QStringLiteral("five"));
        screen.feed("\x1b[2;1H\x1b[M");
        QCOMPARE(screen.lineText(1), QStringLiteral("two"));
        QCOMPARE(screen.lineText(2), QStringLiteral("three"));
        QCOMPARE(screen.lineText(3), QStringLiteral("four"));
        QCOMPARE(screen.lineText(4), QStringLiteral("five"));
    }
    void storeIndexTracksUpdatesAndRemoval()
    {
        SessionStore store;
        SessionProfile first;
        first.id = QStringLiteral("first");
        first.host = QStringLiteral("a.example.com");
        SessionProfile second;
        second.id = QStringLiteral("second");
        second.host = QStringLiteral("b.example.com");
        store.upsert(first);
        store.upsert(second);
        QCOMPARE(store.indexOf(QStringLiteral("second")), 1);
        QVERIFY(store.find(QStringLiteral("first")) != nullptr);

        QVERIFY(store.remove(QStringLiteral("first")));
        QCOMPARE(store.profiles().size(), 1);
        QCOMPARE(store.indexOf(QStringLiteral("second")), 0);
        QVERIFY(store.find(QStringLiteral("first")) == nullptr);

        second.host = QStringLiteral("changed.example.com");
        store.upsert(second);
        QCOMPARE(store.find(QStringLiteral("second"))->host, QStringLiteral("changed.example.com"));
    }


    void recentProfilesUseNewestFirst()
    {
        SessionStore store;
        const QDateTime base = QDateTime::currentDateTimeUtc();
        for (int index = 0; index < 5; ++index) {
            SessionProfile value;
            value.id = QStringLiteral("profile-%1").arg(index);
            value.name = QStringLiteral("Profile %1").arg(index);
            value.host = QStringLiteral("example.com");
            value.lastUsedAt = base.addSecs(index);
            store.upsert(value);
        }
        const QVector<SessionProfile> recent = store.recent(3);
        QCOMPARE(recent.size(), 3);
        QCOMPARE(recent.at(0).id, QStringLiteral("profile-4"));
        QCOMPARE(recent.at(1).id, QStringLiteral("profile-3"));
        QCOMPARE(recent.at(2).id, QStringLiteral("profile-2"));
    }

    void screenHandlesSplitUtf8Chunks()
    {
        TerminalScreen screen(10, 2);
        const QByteArray text = QStringLiteral("A中B").toUtf8();
        screen.feed(text.left(2));
        screen.feed(text.mid(2, 1));
        screen.feed(text.mid(3));
        QCOMPARE(screen.lineText(0), QStringLiteral("A中B"));
    }

    void screenReportsChangedRowsForIncrementalCaches()
    {
        TerminalScreen screen(20, 5);
        TerminalScreen::RowChanges initial = screen.takeRowChanges();
        QVERIFY(initial.all);

        screen.feed(QByteArrayLiteral("hello"));
        TerminalScreen::RowChanges changed = screen.takeRowChanges();
        QVERIFY(!changed.all);
        QVERIFY(changed.rows.contains(screen.absoluteRow(0)));

        screen.feed(QByteArrayLiteral("\x1b[2J"));
        TerminalScreen::RowChanges cleared = screen.takeRowChanges();
        QVERIFY(cleared.all || cleared.rows.size() >= screen.rows());

        TerminalScreen scrolling(20, 4);
        scrolling.setMaxScrollback(2);
        for (int index = 0; index < 12; ++index)
            scrolling.feed(QStringLiteral("line %1\r\n").arg(index).toUtf8());
        scrolling.takeRowChanges();
        scrolling.feed(QByteArrayLiteral("x\r\n"));
        TerminalScreen::RowChanges trimmed = scrolling.takeRowChanges();
        QVERIFY(!trimmed.all);
        QVERIFY(trimmed.trimmedPrefix > 0);
    }


    void socketWakeupDelivers()
    {
        SocketWakeup wakeup;
        QVERIFY(wakeup.isValid());
        QVERIFY(wakeup.readDescriptor() >= 0);
        wakeup.wake();
        QCOMPARE(wakeup.wait(-1, 1000), SocketWakeup::WaitResult::Wake);
        QCOMPARE(wakeup.wait(-1, 10), SocketWakeup::WaitResult::Timeout);
    }


};

QTEST_MAIN(CoreTests)
#include "test_main.moc"
