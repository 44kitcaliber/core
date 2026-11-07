#include "DesktopFiles.h"
#include "FileUtils.h"
#include "Trash.h"
#include "XdgDirs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TestDesktopFiles : public QObject
{
    Q_OBJECT

private slots:
    void xdgDesktopParsing();
    void entriesAndWatcher();
    void fileActions();
    void trashFollowsSpec();
};

void TestDesktopFiles::xdgDesktopParsing()
{
    QCOMPARE(XdgDirs::parseDesktopDir(
                 "XDG_DESKTOP_DIR=\"$HOME/Desktop\"\n", QStringLiteral("/home/me")),
             QStringLiteral("/home/me/Desktop"));
    QCOMPARE(XdgDirs::parseDesktopDir(
                 "XDG_DESKTOP_DIR=\"${HOME}/Schreibtisch\"\n", QStringLiteral("/home/me")),
             QStringLiteral("/home/me/Schreibtisch"));
    QVERIFY(XdgDirs::parseDesktopDir("XDG_DOWNLOAD_DIR=\"x\"\n", QStringLiteral("/home/me")).isEmpty());
}

void TestDesktopFiles::entriesAndWatcher()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QFile file(temp.filePath(QStringLiteral("note.txt")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("x");
    file.close();
    QVERIFY(QDir(temp.path()).mkdir(QStringLiteral("Folder")));
    QFile image(temp.filePath(QStringLiteral("photo.JPG")));
    QVERIFY(image.open(QIODevice::WriteOnly));
    image.close();
    QFile hidden(temp.filePath(QStringLiteral(".hidden")));
    QVERIFY(hidden.open(QIODevice::WriteOnly));
    hidden.close();

    DesktopFiles files;
    files.setPath(temp.path());
    QCOMPARE(files.entries().size(), 3);
    QCOMPARE(files.entries().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Folder"));
    QCOMPARE(files.entries().first().toMap().value(QStringLiteral("isDir")).toBool(), true);
    bool noteFile = false, photoImage = false;
    for (const QVariant &entry : files.entries()) {
        const QVariantMap row = entry.toMap();
        if (row.value(QStringLiteral("name")).toString() == QLatin1String("note.txt"))
            noteFile = row.value(QStringLiteral("kind")).toString() == QLatin1String("File");
        if (row.value(QStringLiteral("name")).toString() == QLatin1String("photo.JPG"))
            photoImage = row.value(QStringLiteral("kind")).toString() == QLatin1String("Image");
    }
    QVERIFY(noteFile);
    QVERIFY(photoImage);

    QSignalSpy spy(&files, &DesktopFiles::entriesChanged);
    QFile created(temp.filePath(QStringLiteral("new.txt")));
    QVERIFY(created.open(QIODevice::WriteOnly));
    created.close();
    QTRY_VERIFY_WITH_TIMEOUT(spy.count() >= 1, 2000);
    QCOMPARE(files.entries().size(), 4);
}

void TestDesktopFiles::fileActions()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    DesktopFiles files;
    files.setPath(temp.path());

    const QString folder = files.newFolder();
    QVERIFY(!folder.isEmpty());
    QVERIFY(QFileInfo::exists(folder));
    QVERIFY(files.newFolder().endsWith(QStringLiteral("untitled folder 2")));

    QFile first(temp.filePath(QStringLiteral("one.txt")));
    QVERIFY(first.open(QIODevice::WriteOnly));
    first.close();
    QFile second(temp.filePath(QStringLiteral("two.txt")));
    QVERIFY(second.open(QIODevice::WriteOnly));
    second.close();

    QVERIFY(files.rename(temp.filePath(QStringLiteral("one.txt")), QStringLiteral("renamed.txt")));
    QVERIFY(QFileInfo::exists(temp.filePath(QStringLiteral("renamed.txt"))));
    QVERIFY(!files.rename(temp.filePath(QStringLiteral("renamed.txt")),
                          QStringLiteral("two.txt")));

    QVERIFY(files.moveInto({temp.filePath(QStringLiteral("two.txt"))}, folder));
    QVERIFY(QFileInfo::exists(folder + QStringLiteral("/two.txt")));

    QVERIFY(files.combine(temp.filePath(QStringLiteral("renamed.txt")), folder));

    // Moving a symlink to a directory must move the link itself, not the target directory.
    const QString realDir = temp.filePath(QStringLiteral("real_dir"));
    QVERIFY(QDir().mkpath(realDir));
    QFile inside(realDir + QStringLiteral("/keep.txt"));
    QVERIFY(inside.open(QIODevice::WriteOnly));
    inside.write("stay");
    inside.close();
    const QString dirLink = temp.filePath(QStringLiteral("dir_link"));
    QVERIFY(QFile::link(realDir, dirLink));
    const QString movedLink = temp.filePath(QStringLiteral("moved_link"));
    QVERIFY(FileUtils::movePath(dirLink, movedLink));
    QVERIFY(QFileInfo(movedLink).isSymLink());
    QCOMPARE(QFileInfo(movedLink).symLinkTarget(), realDir);
    QVERIFY(QFileInfo::exists(realDir + QStringLiteral("/keep.txt")));
}

void TestDesktopFiles::trashFollowsSpec()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    qputenv("XDG_DATA_HOME", temp.filePath(QStringLiteral("data")).toUtf8());
    QDir().mkpath(temp.filePath(QStringLiteral("data")));
    QFile source(temp.filePath(QStringLiteral("keep me.txt")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write("hello");
    source.close();

    Trash trash;
    QVERIFY(!trash.full());
    QVERIFY(trash.trash({temp.filePath(QStringLiteral("keep me.txt"))}));
    QVERIFY(!QFileInfo::exists(temp.filePath(QStringLiteral("keep me.txt"))));
    QVERIFY(QFileInfo::exists(temp.filePath(QStringLiteral("data/Trash/files/keep me.txt"))));
    QFile info(temp.filePath(QStringLiteral("data/Trash/info/keep me.txt.trashinfo")));
    QVERIFY(info.open(QIODevice::ReadOnly));
    const QByteArray record = info.readAll();
    QVERIFY(record.startsWith("[Trash Info]\nPath="));
    QVERIFY(record.contains("DeletionDate="));
    QVERIFY(record.contains("keep%20me.txt"));
    QVERIFY(trash.full());

    QVERIFY(trash.empty());
    QVERIFY(!trash.full());
    QSignalSpy watchSpy(&trash, &Trash::changed);
    QFile direct(temp.filePath(QStringLiteral("data/Trash/files/direct.txt")));
    QVERIFY(direct.open(QIODevice::WriteOnly));
    direct.close();
    QTRY_VERIFY_WITH_TIMEOUT(watchSpy.count() >= 1, 2000);
    QVERIFY(trash.full());
    QVERIFY(trash.empty());
    QVERIFY(!trash.full());
    QVERIFY(QDir(temp.filePath(QStringLiteral("data/Trash/files"))).exists());
    qunsetenv("XDG_DATA_HOME");
}

QTEST_MAIN(TestDesktopFiles)
#include "tst_desktop_files.moc"
