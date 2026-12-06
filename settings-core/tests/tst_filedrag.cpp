#include "FileDrag.h"
#include "DesktopFiles.h"

#include <QDir>
#include <QFile>
#include <QMimeData>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest/QtTest>

class TestFileDrag : public QObject
{
    Q_OBJECT

private slots:
    void buildMimeDataPopulatesStandardAndInternalTypes()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString f1 = tmp.filePath(QStringLiteral("alpha file.txt"));
        const QString f2 = tmp.filePath(QStringLiteral("beta.png"));

        auto mime = FileDrag::buildMimeData({f1, f2}, QStringLiteral("DP-1"));
        QVERIFY(mime != nullptr);
        QVERIFY(mime->hasUrls());
        QCOMPARE(mime->urls().size(), 2);
        QCOMPARE(mime->urls().at(0), QUrl::fromLocalFile(f1));
        QCOMPARE(mime->urls().at(1), QUrl::fromLocalFile(f2));

        QVERIFY(mime->hasFormat(QStringLiteral("text/uri-list")));
        QVERIFY(mime->hasFormat(QStringLiteral("x-special/gnome-copied-files")));
        const QByteArray gnome = mime->data(QStringLiteral("x-special/gnome-copied-files"));
        QVERIFY(gnome.startsWith("copy\nfile://"));
        QVERIFY(gnome.contains("alpha%20file.txt"));
        QVERIFY(gnome.contains("beta.png"));

        QCOMPARE(mime->text(), f1 + QLatin1Char('\n') + f2);
        QCOMPARE(mime->data(QString::fromLatin1(FileDrag::InternalMimeType)), QByteArray("DP-1"));
    }

    void buildMimeDataEmptyReturnsNull()
    {
        QVERIFY(FileDrag::buildMimeData({}, QStringLiteral("DP-1")) == nullptr);
        QVERIFY(FileDrag::buildMimeData({QString()}, QStringLiteral("DP-1")) == nullptr);
    }

    void renderDragPixmapScalesForHidpiAndMultiBadge()
    {
        const QPixmap pm1x = FileDrag::renderDragPixmap({QStringLiteral("/tmp/a.txt")}, QString(), 56, 1.0);
        QCOMPARE(pm1x.devicePixelRatio(), 1.0);
        QCOMPARE(pm1x.width(), 80);
        QCOMPARE(pm1x.height(), 80);

        const QPixmap pm2x = FileDrag::renderDragPixmap(
            {QStringLiteral("/tmp/a.txt"), QStringLiteral("/tmp/b.txt"), QStringLiteral("/tmp/c.txt")},
            QString(), 56, 2.0);
        QCOMPARE(pm2x.devicePixelRatio(), 2.0);
        QCOMPARE(pm2x.width(), 160);
        QCOMPARE(pm2x.height(), 160);
    }

    void desktopFilesCopyIntoHandlesCollisions()
    {
        QTemporaryDir srcDir;
        QTemporaryDir dstDir;
        QVERIFY(srcDir.isValid() && dstDir.isValid());
        const QString srcFile = srcDir.filePath(QStringLiteral("note.txt"));
        {
            QFile f(srcFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello");
        }
        DesktopFiles df;
        df.setPath(dstDir.path());
        QVERIFY(df.copyInto({srcFile}, dstDir.path()));
        QVERIFY(QFile::exists(dstDir.filePath(QStringLiteral("note.txt"))));
        QVERIFY(QFile::exists(srcFile));
        // Second copy creates "note copy.txt"
        QVERIFY(df.copyInto({srcFile}, dstDir.path()));
        QVERIFY(QFile::exists(dstDir.filePath(QStringLiteral("note copy.txt"))));
    }
};

QTEST_MAIN(TestFileDrag)
#include "tst_filedrag.moc"
