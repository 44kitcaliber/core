#include "ClearIconBuilder.h"
#include "IconCache.h"
#include "ThemeIconCache.h"
#include "WacosIconStyle.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

// LerpFiles.IconCache's on-disk contract: exact PNG size, a sidecar keyed by
// the theme index and icon source mtimes, and invalidation when either changes.
class TestIconCache : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void cachePathsCarryThemePixelsAndName();
    void rendersExactPixelSizeAndWritesMetadata();
    void freshTracksIconAndThemeIndexMtimes();
    void missingIconLeavesNoCacheEntry();
    void resolvesDarkAndLightThemeVariants();
    void resolvesIconStyleVariants();
    void buildsNativeClearAppIconsOnly();
    void pathIconsFollowTheIconStyle();
    void wacosDarkPrefersDarkBaseTheme();
    void wacosStylesKeepFoldersAndTrash();

private:
    QString makeTheme(const QString &name, const QString &icon);
    QString m_root;
    QString m_themeDir;
    QTemporaryDir m_home;
};

void TestIconCache::init()
{
    QVERIFY(m_home.isValid());
    qputenv("XDG_CACHE_HOME", QFile::encodeName(m_home.filePath(QStringLiteral("cache"))));
    m_root = m_home.filePath(QStringLiteral("icons"));
    QVERIFY(QDir().mkpath(m_root));
    QIcon::setThemeSearchPaths({m_root});
    QIcon::setThemeName(QStringLiteral("LerpTest"));
    QIcon::setFallbackThemeName(QString());
}

void TestIconCache::cleanup()
{
    QDir(m_home.filePath(QStringLiteral("cache"))).removeRecursively();
    QDir(m_root).removeRecursively();
}

QString TestIconCache::makeTheme(const QString &name, const QString &icon)
{
    const QString theme = m_root + QLatin1Char('/') + name;
    const QString apps = theme + QStringLiteral("/apps/scalable");
    if (!QDir().mkpath(apps))
        return QString();
    QFile index(theme + QStringLiteral("/index.theme"));
    if (!index.open(QIODevice::WriteOnly | QIODevice::Text))
        return QString();
    index.write("[Icon Theme]\nName=Lerp Test\nDirectories=apps/scalable\n\n"
                "[apps/"
                "scalable]\nSize=64\nType=Scalable\nMinSize=1\nMaxSize="
                "1024\nContext=Applications\n");
    index.close();

    const QString svg = apps + QLatin1Char('/') + icon + QStringLiteral(".svg");
    QFile file(svg);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return QString();
    file.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'>"
               "<rect x='4' y='4' width='56' height='56' rx='12' "
               "fill='#0a84ff'/></svg>\n");
    file.close();
    m_themeDir = theme;
    return svg;
}

void TestIconCache::cachePathsCarryThemePixelsAndName()
{
    QCOMPARE(ThemeIconCache::pngPath(QStringLiteral("LerpTest"), 98, QStringLiteral("folder")),
             ThemeIconCache::cacheRoot() + QStringLiteral("/LerpTest/98/folder.png"));
    QCOMPARE(ThemeIconCache::metaPath(QStringLiteral("LerpTest"), 98, QStringLiteral("folder")),
             ThemeIconCache::cacheRoot() + QStringLiteral("/LerpTest/98/folder.json"));
    // A name with a slash cannot escape the cache directory.
    const QString guarded = ThemeIconCache::pngPath(QStringLiteral("T"), 1, QStringLiteral("../x"));
    QVERIFY(!guarded.contains(QStringLiteral("/../")));
    QVERIFY(guarded.startsWith(ThemeIconCache::themeDir(QStringLiteral("T")) + QLatin1Char('/')));
}

void TestIconCache::rendersExactPixelSizeAndWritesMetadata()
{
    const QString svg = makeTheme(QStringLiteral("LerpTest"), QStringLiteral("test-icon"));
    QVERIFY(!svg.isEmpty());
    const ThemeIconCache::ThemeIndex index(QStringLiteral("LerpTest"));
    QCOMPARE(index.source(QStringLiteral("test-icon")).path, svg);

    const QString png = ThemeIconCache::pngPath(QStringLiteral("LerpTest"), 97, QStringLiteral("test-icon"));
    const QString meta = ThemeIconCache::metaPath(QStringLiteral("LerpTest"), 97, QStringLiteral("test-icon"));
    QString error;
    QVERIFY2(
        ThemeIconCache::render(QStringLiteral("LerpTest"), QStringLiteral("test-icon"), 97, png, meta, &error, &index),
        qPrintable(error));
    QVERIFY(QFileInfo::exists(png));
    QCOMPARE(QImageReader(png).size(), QSize(97, 97));
    QVERIFY(ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), QStringLiteral("test-icon"), 97));

    QFile file(meta);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(json.value(QStringLiteral("theme")).toString(), QStringLiteral("LerpTest"));
    QCOMPARE(json.value(QStringLiteral("name")).toString(), QStringLiteral("test-icon"));
    QCOMPARE(json.value(QStringLiteral("px")).toInt(), 97);
    QCOMPARE(json.value(QStringLiteral("source")).toString(), svg);
}

void TestIconCache::freshTracksIconAndThemeIndexMtimes()
{
    const QString svg = makeTheme(QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"));
    QVERIFY(!svg.isEmpty());
    const ThemeIconCache::ThemeIndex index(QStringLiteral("LerpTest"));
    const QString png = ThemeIconCache::pngPath(QStringLiteral("LerpTest"), 48, QStringLiteral("fresh-icon"));
    const QString meta = ThemeIconCache::metaPath(QStringLiteral("LerpTest"), 48, QStringLiteral("fresh-icon"));
    QVERIFY(ThemeIconCache::render(QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48, png, meta, nullptr,
                                  &index));
    QVERIFY(ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48));

    // The icon file changed: the old PNG must not be served.
    QFile iconFile(svg);
    QVERIFY(iconFile.open(QIODevice::ReadWrite));
    iconFile.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'/>");
    QVERIFY(iconFile.flush());
    QVERIFY(iconFile.setFileTime(QFileInfo(svg).lastModified().addSecs(3), QFileDevice::FileModificationTime));
    iconFile.close();
    QVERIFY(!ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48));

    // Rendering again rewrites the sidecar from the current source mtime.
    QVERIFY(ThemeIconCache::render(QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48, png, meta));
    QVERIFY(ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48));

    // A theme index update invalidates the entry even when the icon is unchanged.
    const QString indexPath = m_themeDir + QStringLiteral("/index.theme");
    QFile indexFile(indexPath);
    QVERIFY(indexFile.open(QIODevice::Append | QIODevice::Text));
    indexFile.write("\n# updated\n");
    QVERIFY(indexFile.flush());
    QVERIFY(indexFile.setFileTime(QFileInfo(indexPath).lastModified().addSecs(3), QFileDevice::FileModificationTime));
    indexFile.close();
    QVERIFY(!ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), QStringLiteral("fresh-icon"), 48));
}

void TestIconCache::missingIconLeavesNoCacheEntry()
{
    const QString svg = makeTheme(QStringLiteral("LerpTest"), QStringLiteral("known"));
    QVERIFY(!svg.isEmpty());
    const ThemeIconCache::ThemeIndex index(QStringLiteral("LerpTest"));
    const QString png = ThemeIconCache::pngPath(QStringLiteral("LerpTest"), 32, QStringLiteral("not-there"));
    const QString meta = ThemeIconCache::metaPath(QStringLiteral("LerpTest"), 32, QStringLiteral("not-there"));
    QString error;
    QVERIFY(
        !ThemeIconCache::render(QStringLiteral("LerpTest"), QStringLiteral("not-there"), 32, png, meta, &error, &index));
    QVERIFY(!QFileInfo::exists(png));
    QVERIFY(!QFileInfo::exists(meta));
}

void TestIconCache::resolvesDarkAndLightThemeVariants()
{
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Light"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("Breeze"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("Breeze-dark"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("SoloPack"), QStringLiteral("folder")).isEmpty());

    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("MacOS-Like-Dark"), false),
             QStringLiteral("MacOS-Like-Light"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("MacOS-Like-Light"), true),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("MacOS-Like-Dark"), true),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("Breeze-dark"), false),
             QStringLiteral("Breeze"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("Breeze"), true),
             QStringLiteral("Breeze-dark"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("SoloPack"), false),
             QStringLiteral("SoloPack"));
    QCOMPARE(ThemeIconCache::resolveVariant(QStringLiteral("SoloPack"), true),
             QStringLiteral("SoloPack"));
}

void TestIconCache::resolvesIconStyleVariants()
{
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Light"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Clear-Dark"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("MacOS-Like-Clear-Light"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("SoloPack"), QStringLiteral("folder")).isEmpty());

    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("default"), true),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("default"), false),
             QStringLiteral("MacOS-Like-Light"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Light"), QStringLiteral("dark"), false),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("clear"), true),
             QStringLiteral("MacOS-Like-Clear-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Dark"), QStringLiteral("clear"), false),
             QStringLiteral("MacOS-Like-Clear-Light"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Light"), QStringLiteral("tinted"), true),
             QStringLiteral("MacOS-Like-Clear-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Clear-Dark"), QStringLiteral("tinted"), false),
             QStringLiteral("MacOS-Like-Clear-Light"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Clear-Dark"), QStringLiteral("default"), true),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Clear-Dark"), QStringLiteral("default"), false),
             QStringLiteral("MacOS-Like-Light"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("MacOS-Like-Clear-Light"), QStringLiteral("dark"), false),
             QStringLiteral("MacOS-Like-Dark"));
    QCOMPARE(ThemeIconCache::resolveStyle(QStringLiteral("SoloPack"), QStringLiteral("clear"), true),
             QStringLiteral("SoloPack"));
}

void TestIconCache::buildsNativeClearAppIconsOnly()
{
    const QString base = m_root + QStringLiteral("/MockPack-Light");
    const QString appsSvg = base + QStringLiteral("/apps/scalable");
    const QString appsPng = base + QStringLiteral("/apps/256");
    QVERIFY(QDir().mkpath(appsSvg));
    QVERIFY(QDir().mkpath(appsPng));

    QFile svg(appsSvg + QStringLiteral("/demo-app.svg"));
    QVERIFY(svg.open(QIODevice::WriteOnly | QIODevice::Text));
    svg.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64' viewBox='0 0 64 64'>"
              "<rect x='4' y='4' width='56' height='56' rx='13' fill='#0a84ff'/>"
              "<circle cx='32' cy='32' r='14' fill='#ffffff'/></svg>\n");
    svg.close();

    QVERIFY(QFile::link(QStringLiteral("demo-app.svg"), appsSvg + QStringLiteral("/demo-alias.svg")));

    QFile folderSvg(appsSvg + QStringLiteral("/folder-custom.svg"));
    QVERIFY(folderSvg.open(QIODevice::WriteOnly | QIODevice::Text));
    folderSvg.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'>"
                    "<rect x='4' y='4' width='56' height='56' fill='#0a84ff'/></svg>\n");
    folderSvg.close();

    QImage flat(192, 192, QImage::Format_ARGB32);
    flat.fill(Qt::transparent);
    {
        QPainter p(&flat);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(214, 118, 88));
        p.drawRoundedRect(16, 16, 160, 160, 36, 36);
        p.setBrush(Qt::white);
        p.drawRect(68, 68, 56, 56);
    }
    QVERIFY(flat.save(appsPng + QStringLiteral("/flat-app.png"), "PNG"));

    const QString outDir = m_home.filePath(QStringLiteral("clear-out"));
    ClearIconBuilder::Options opts;
    opts.sourceDir = base;
    opts.destDir = outDir;
    opts.baseName = QStringLiteral("MockPack");
    opts.includeApps = false;

    const ClearIconBuilder::Result r = ClearIconBuilder::ensureThemes(opts);
    QVERIFY2(r.ok, qPrintable(r.error));
    QCOMPARE(r.rendered, 2);
    QCOMPARE(r.failed, 0);
    QCOMPARE(r.symlinks, 1);

    const QString lightDemo = outDir + QStringLiteral("/MockPack-Clear-Light/apps/192/demo-app.png");
    const QString darkDemo = outDir + QStringLiteral("/MockPack-Clear-Dark/apps/192/demo-app.png");
    const QString lightFlat = outDir + QStringLiteral("/MockPack-Clear-Light/apps/192/flat-app.png");
    const QString darkAlias = outDir + QStringLiteral("/MockPack-Clear-Dark/apps/192/demo-alias.png");

    QVERIFY(QFileInfo::exists(lightDemo));
    QVERIFY(QFileInfo::exists(darkDemo));
    QVERIFY(QFileInfo::exists(lightFlat));
    QVERIFY(QFileInfo(darkAlias).isSymLink());
    QVERIFY(!QFileInfo::exists(outDir + QStringLiteral("/MockPack-Clear-Light/apps/192/folder-custom.png")));
    QVERIFY(!QFileInfo::exists(outDir + QStringLiteral("/MockPack-Clear-Light/places")));

    QImage ld(lightDemo);
    QImage dd(darkDemo);
    QCOMPARE(ld.size(), QSize(192, 192));
    QCOMPARE(dd.size(), QSize(192, 192));
    // Plate center should stay translucent while foreground glyph center is bright and opaque.
    QVERIFY(qAlpha(ld.pixel(32, 32)) > 10 && qAlpha(ld.pixel(32, 32)) < 110);
    QVERIFY(qAlpha(ld.pixel(96, 86)) > 170);
    QVERIFY(qAlpha(dd.pixel(96, 86)) > 170);
}

// Desktop entries may name their icon by path (Icon=/home/u/.local/share/icons/app.png). Those
// icons go through the cache too and get the same style as theme icons: the Clear themes' look and
// the WacOS filters.
void TestIconCache::pathIconsFollowTheIconStyle()
{
    QVERIFY(!makeTheme(QStringLiteral("LerpTest"), QStringLiteral("unused")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("LerpTest-Clear-Dark"), QStringLiteral("unused")).isEmpty());

    // A white glyph on a blue squircle, like an app icon.
    const QString icon = m_home.filePath(QStringLiteral("app.png"));
    {
        QImage img(128, 128, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x0a, 0x84, 0xff));
        p.drawRoundedRect(QRectF(8, 8, 112, 112), 26, 26);
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(44, 44, 40, 40));
        p.end();
        QVERIFY(img.save(icon, "PNG"));
    }
    ThemeIconCache::setClearRenderer(&ClearIconBuilder::renderFile);

    auto renderIn = [&](const QString &theme) {
        const QString png = ThemeIconCache::pngPath(theme, 64, icon);
        const QString meta = ThemeIconCache::metaPath(theme, 64, icon);
        QString error;
        if (!ThemeIconCache::render(theme, icon, 64, png, meta, &error)) {
            qWarning() << theme << error;
            return QImage();
        }
        if (!ThemeIconCache::fresh(png, meta, theme, icon, 64))
            return QImage();
        return QImage(png).convertToFormat(QImage::Format_ARGB32);
    };

    const QImage plain = renderIn(QStringLiteral("LerpTest"));
    QVERIFY(!plain.isNull());
    QCOMPARE(plain.size(), QSize(64, 64));
    // The plain theme keeps the file's pixels: the blue body at a body point.
    const QColor body = plain.pixelColor(14, 32);
    QVERIFY2(body.blue() > 200 && body.red() < 60, qPrintable(body.name()));

    // The Clear theme turns the blue body into glass: no longer the saturated app colour.
    const QImage clear = renderIn(QStringLiteral("LerpTest-Clear-Dark"));
    QVERIFY(!clear.isNull());
    QCOMPARE(clear.size(), QSize(64, 64));
    const QColor clearBody = clear.pixelColor(14, 32);
    QVERIFY2(clearBody.blue() - clearBody.red() < body.blue() - body.red() - 60, qPrintable(clearBody.name(QColor::HexArgb)));

    // A WacOS pseudo theme applies the WacOS filter to the file as well.
    const QString wacos = WacosIconStyle::themeName(QStringLiteral("LerpTest"), QStringLiteral("clear"), true, QColor());
    const QImage styled = renderIn(wacos);
    QVERIFY(!styled.isNull());
    const QColor wacosBody = styled.pixelColor(14, 32);
    QVERIFY2(wacosBody.blue() - wacosBody.red() < body.blue() - body.red() - 60, qPrintable(wacosBody.name(QColor::HexArgb)));

    // The icon file is the entry's source: when the app rewrites it, the cached PNG goes stale.
    const QString png = ThemeIconCache::pngPath(QStringLiteral("LerpTest"), 64, icon);
    const QString meta = ThemeIconCache::metaPath(QStringLiteral("LerpTest"), 64, icon);
    QVERIFY(ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), icon, 64));
    QFile f(icon);
    QVERIFY(f.open(QIODevice::ReadWrite));
    QVERIFY(f.setFileTime(QFileInfo(icon).lastModified().addSecs(3), QFileDevice::FileModificationTime));
    f.close();
    QVERIFY(!ThemeIconCache::fresh(png, meta, QStringLiteral("LerpTest"), icon, 64));

    // The cache entry for a path stays inside the theme directory.
    QVERIFY(png.startsWith(ThemeIconCache::themeDir(QStringLiteral("LerpTest")) + QLatin1Char('/')));
    QCOMPARE(png.count(QLatin1Char('/')), ThemeIconCache::themeDir(QStringLiteral("LerpTest")).count(QLatin1Char('/')) + 2);
}

void TestIconCache::wacosDarkPrefersDarkBaseTheme()
{
    QVERIFY(!makeTheme(QStringLiteral("LerpTest"), QStringLiteral("demo")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("LerpTest-dark"), QStringLiteral("demo")).isEmpty());

    IconCache cache;
    cache.setTheme(QStringLiteral("LerpTest"));

    QCOMPARE(cache.setThemeForStyleSource(QStringLiteral("dark"), true, QStringLiteral("wacos"), QStringLiteral("#0a84ff")),
             QStringLiteral("LerpTest-dark@wacos-dark-d"));
    QCOMPARE(cache.setThemeForStyleSource(QStringLiteral("dark"), false, QStringLiteral("wacos"), QStringLiteral("#0a84ff")),
             QStringLiteral("LerpTest-dark@wacos-dark-l"));
    QCOMPARE(cache.setThemeForStyleSource(QStringLiteral("clear"), true, QStringLiteral("wacos"), QStringLiteral("#0a84ff")),
             QStringLiteral("LerpTest@wacos-clear-d"));
    QCOMPARE(cache.setThemeForStyleSource(QStringLiteral("tinted"), false, QStringLiteral("wacos"), QStringLiteral("#0a84ff")),
             QStringLiteral("LerpTest@wacos-tinted-l-0a84ff"));
    QCOMPARE(cache.setThemeForStyleSource(QStringLiteral("default"), false, QStringLiteral("wacos"), QStringLiteral("#0a84ff")),
             QStringLiteral("LerpTest"));
}

void TestIconCache::wacosStylesKeepFoldersAndTrash()
{
    QVERIFY(!makeTheme(QStringLiteral("LerpTest"), QStringLiteral("folder")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("LerpTest"), QStringLiteral("user-trash")).isEmpty());
    QVERIFY(!makeTheme(QStringLiteral("LerpTest"), QStringLiteral("demo")).isEmpty());
    // The dark variant draws its folder red, so the test can tell which variant a kept icon came from.
    QVERIFY(!makeTheme(QStringLiteral("LerpTest-dark"), QStringLiteral("user-trash")).isEmpty());
    const QString darkFolder = makeTheme(QStringLiteral("LerpTest-dark"), QStringLiteral("folder"));
    QVERIFY(!darkFolder.isEmpty());
    QFile svg(darkFolder);
    QVERIFY(svg.open(QIODevice::WriteOnly | QIODevice::Text));
    svg.write("<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'>"
              "<rect x='4' y='4' width='56' height='56' rx='12' fill='#ff3b30'/></svg>\n");
    svg.close();

    auto bodyOf = [](const QString &theme, const QString &icon) {
        const QString png = ThemeIconCache::pngPath(theme, 64, icon);
        QString error;
        if (!ThemeIconCache::render(theme, icon, 64, png, ThemeIconCache::metaPath(theme, 64, icon), &error)) {
            qWarning() << theme << icon << error;
            return QColor();
        }
        return QImage(png).convertToFormat(QImage::Format_ARGB32).pixelColor(32, 32);
    };
    const QString clearLight = WacosIconStyle::themeName(QStringLiteral("LerpTest"), QStringLiteral("clear"), false, QColor());
    const QString clearDark = WacosIconStyle::themeName(QStringLiteral("LerpTest"), QStringLiteral("clear"), true, QColor());
    const QString tintedDark = WacosIconStyle::themeName(QStringLiteral("LerpTest"), QStringLiteral("tinted"), true, QColor());

    // Apps turn into glass; folders and the Trash keep their own pixels.
    const QColor app = bodyOf(clearLight, QStringLiteral("demo"));
    QVERIFY2(app.isValid() && app.blue() - app.red() < 150, qPrintable(app.name(QColor::HexArgb)));
    QCOMPARE(bodyOf(clearLight, QStringLiteral("folder")).name(), QStringLiteral("#0a84ff"));
    QCOMPARE(bodyOf(clearLight, QStringLiteral("user-trash")).name(), QStringLiteral("#0a84ff"));
    // Dark tones take the dark variant's folder, in every style.
    QCOMPARE(bodyOf(tintedDark, QStringLiteral("folder")).name(), QStringLiteral("#ff3b30"));
    QCOMPARE(bodyOf(clearDark, QStringLiteral("folder")).name(), QStringLiteral("#ff3b30"));
    // Only the Trash turns grey in dark Clear (WacOS).
    const QColor grey = bodyOf(clearDark, QStringLiteral("user-trash"));
    QVERIFY2(grey.red() == grey.green() && grey.green() == grey.blue() && grey.alpha() == 255, qPrintable(grey.name(QColor::HexArgb)));
    QVERIFY(WacosIconStyle::keepsOwnStyle(QStringLiteral("folder_color_blue")));
    QVERIFY(!WacosIconStyle::keepsOwnStyle(QStringLiteral("org.gnome.Nautilus")));
}

QTEST_MAIN(TestIconCache)
#include "tst_iconcache.moc"
