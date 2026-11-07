#include "PathInfo.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

// LerpFiles.PathInfo: native file facts for the Dock's pinned files and folders.
class TestPathInfo : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void uriUsesGLibEscaping();
    void infoReportsKindMimeAndIcons();
    void sharedThumbnailNeedsMatchingMTime();
    void execExpandsFieldCodes();
    void thumbnailerFillsTheSharedCache();

private:
    QTemporaryDir m_home;
    QString writeFile(const QString &name, const QByteArray &bytes);
};

void TestPathInfo::init()
{
    QVERIFY(m_home.isValid());
    // Keep the user's real caches and thumbnailers out of the test.
    qputenv("XDG_CACHE_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("cache"))));
    qputenv("XDG_DATA_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("data"))));
    // our test thumbnailer dir first; the system dirs stay for shared-mime-info
    qputenv("XDG_DATA_DIRS", QFile::encodeName(m_home.filePath(QStringLiteral("share")))
                                 + ":/usr/local/share:/usr/share");
}

QString TestPathInfo::writeFile(const QString &name, const QByteArray &bytes)
{
    const QString path = m_home.filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write(bytes);
    return path;
}

void TestPathInfo::uriUsesGLibEscaping()
{
    // Same bytes g_filename_to_uri() produces, so the md5 key matches Nautilus' cache.
    QCOMPARE(PathInfo::fileUri(QStringLiteral("/tmp/My Notes (1)#2.txt")),
             QStringLiteral("file:///tmp/My%20Notes%20(1)%232.txt"));
    QCOMPARE(PathInfo::fileUri(QStringLiteral("/tmp/café")),
             QStringLiteral("file:///tmp/caf%C3%A9"));
    QCOMPARE(PathInfo::thumbnailKey(QStringLiteral("/tmp/a")),
             QString::fromLatin1(QCryptographicHash::hash("file:///tmp/a",
                                                          QCryptographicHash::Md5).toHex()));
}

void TestPathInfo::infoReportsKindMimeAndIcons()
{
    PathInfo info;
    QVERIFY(QDir().mkpath(m_home.filePath(QStringLiteral("Folder"))));
    const QVariantMap dir = info.info(m_home.filePath(QStringLiteral("Folder")));
    QCOMPARE(dir.value(QStringLiteral("kind")).toString(), QStringLiteral("d"));
    QCOMPARE(dir.value(QStringLiteral("icon")).toString(), QStringLiteral("folder"));

    const QString text = writeFile(QStringLiteral("notes.txt"), "hello\n");
    const QVariantMap file = info.info(text);
    QCOMPARE(file.value(QStringLiteral("kind")).toString(), QStringLiteral("f"));
    QCOMPARE(file.value(QStringLiteral("mime")).toString(), QStringLiteral("text/plain"));
    QCOMPARE(file.value(QStringLiteral("icon")).toString(), QStringLiteral("text-plain"));
    QCOMPARE(file.value(QStringLiteral("genericIcon")).toString(), QStringLiteral("text-x-generic"));
    QCOMPARE(file.value(QStringLiteral("thumb")).toString(), QString());

    QCOMPARE(info.info(m_home.filePath(QStringLiteral("gone"))).value(QStringLiteral("kind")).toString(),
             QStringLiteral("x"));
}

void TestPathInfo::sharedThumbnailNeedsMatchingMTime()
{
    const QString doc = writeFile(QStringLiteral("doc.txt"), "x");
    const QString dir = m_home.filePath(QStringLiteral("cache/thumbnails/x-large"));
    QVERIFY(QDir().mkpath(dir));
    const QString thumb = dir + QLatin1Char('/') + PathInfo::thumbnailKey(doc) + QStringLiteral(".png");

    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QString mtime = QString::number(QFileInfo(doc).lastModified().toSecsSinceEpoch());
    image.setText(QStringLiteral("Thumb::MTime"), QString::number(mtime.toLongLong() - 60));
    QVERIFY(image.save(thumb, "PNG"));
    QCOMPARE(PathInfo::sharedThumbnail(doc), QString());     // stale: the file changed since

    image.setText(QStringLiteral("Thumb::MTime"), mtime);
    QVERIFY(image.save(thumb, "PNG"));
    QCOMPARE(PathInfo::sharedThumbnail(doc), thumb);
    PathInfo info;
    QCOMPARE(info.info(doc).value(QStringLiteral("thumb")).toString(), thumb);
}

void TestPathInfo::execExpandsFieldCodes()
{
    const QStringList argv = PathInfo::expandExec(
        QStringLiteral("thumb -s %s \"%i\" %u -o %o 100%%"),
        QStringLiteral("/tmp/a b.mp4"), QStringLiteral("/tmp/out.png"), 256);
    QCOMPARE(argv, (QStringList{QStringLiteral("thumb"), QStringLiteral("-s"), QStringLiteral("256"),
                                QStringLiteral("/tmp/a b.mp4"), QStringLiteral("file:///tmp/a%20b.mp4"),
                                QStringLiteral("-o"), QStringLiteral("/tmp/out.png"),
                                QStringLiteral("100%")}));
}

void TestPathInfo::thumbnailerFillsTheSharedCache()
{
    // A registered thumbnailer for PNG that just copies its input to %o.
    QVERIFY(QDir().mkpath(m_home.filePath(QStringLiteral("share/thumbnailers"))));
    const QByteArray entry =
        "[Thumbnailer Entry]\nTryExec=sh\nExec=sh -c 'cp \"$0\" \"$1\"' %i %o\nMimeType=image/png;\n";
    QVERIFY(!writeFile(QStringLiteral("share/thumbnailers/copy.thumbnailer"), entry).isEmpty());
    const QList<PathInfo::Thumbnailer> registered = PathInfo::thumbnailers();
    QVERIFY(!registered.isEmpty());
    QVERIFY(registered.first().exec.startsWith(QStringLiteral("sh -c")));   // first dir wins

    const QString picture = m_home.filePath(QStringLiteral("picture.png"));
    QImage image(600, 300, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QVERIFY(image.save(picture, "PNG"));

    PathInfo info;
    QSignalSpy ready(&info, &PathInfo::thumbnailReady);
    info.requestThumbnail(picture);
    QVERIFY(ready.wait(10000));
    const QString thumb = ready.first().at(1).toString();
    QCOMPARE(thumb, m_home.filePath(QStringLiteral("cache/thumbnails/large/"))
                        + PathInfo::thumbnailKey(picture) + QStringLiteral(".png"));

    QCOMPARE(PathInfo::pngText(thumb, QStringLiteral("Thumb::URI")), PathInfo::fileUri(picture));
    QCOMPARE(PathInfo::pngText(thumb, QStringLiteral("Thumb::MTime")),
             QString::number(QFileInfo(picture).lastModified().toSecsSinceEpoch()));
    QCOMPARE(QImageReader(thumb).size(), QSize(256, 128));  // scaled into the "large" bucket
    QCOMPARE(PathInfo::sharedThumbnail(picture), thumb);    // and now found like any cached preview
}

QTEST_GUILESS_MAIN(TestPathInfo)
#include "tst_pathinfo.moc"
