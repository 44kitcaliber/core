#include "ThemeIconCache.h"

#include "FileUtils.h"
#include "WacosIconStyle.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPixmap>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <memory>

namespace {

// 2: folders and the Trash keep their own look under WacOS styles.
constexpr int kMetaVersion = 2;

QString cleanName(const QString &name)
{
    // Keep names within a single path component so '/' and '..' cannot escape the cache.
    const QByteArray encoded = QUrl::toPercentEncoding(name);
    return QString::fromLatin1(encoded).replace(QLatin1Char('%'), QLatin1Char('_'));
}

QString stripVariant(const QString &name)
{
    const int at = name.indexOf(QLatin1Char('@'));
    return at > 0 ? name.left(at) : name;
}

QStringList inheritsOf(const QString &indexPath)
{
    QStringList out;
    const QString raw = FileUtils::readIniSection(
        indexPath, QStringLiteral("[Icon Theme]"), Qt::CaseInsensitive)
                            .value(QStringLiteral("inherits"));
    for (const QString &value : raw.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString v = value.trimmed();
        if (!v.isEmpty())
            out << v;
    }
    return out;
}

QStringList themeChain(const QString &theme)
{
    QStringList chain;
    QSet<QString> seen;
    QStringList todo{theme};
    while (!todo.isEmpty() && chain.size() < 16) {
        const QString current = todo.takeFirst();
        if (current.isEmpty() || seen.contains(current))
            continue;
        seen.insert(current);
        chain << current;
        for (const QString &root : ThemeIconCache::themeSearchPaths()) {
            const QString index = root + QLatin1Char('/') + current + QStringLiteral("/index.theme");
            if (QFileInfo::exists(index)) {
                todo << inheritsOf(index);
                break;
            }
        }
    }
    if (!seen.contains(QStringLiteral("hicolor")))
        chain << QStringLiteral("hicolor");
    return chain;
}

QString entryStem(const QString &theme, int px, const QString &name)
{
    return ThemeIconCache::themeDir(theme) + QLatin1Char('/') + QString::number(px) + QLatin1Char('/') + cleanName(name);
}

bool validSuffix(const QString &suffix)
{
    const QString s = suffix.toLower();
    return s == QLatin1String("png") || s == QLatin1String("svg") || s == QLatin1String("svgz") ||
           s == QLatin1String("xpm");
}

bool mtimeMatches(const QJsonObject &json, const QString &pathKey, const QString &mtimeKey)
{
    const QString path = json.value(pathKey).toString();
    if (path.isEmpty())
        return true;
    const QFileInfo info(path);
    return info.isFile() && info.lastModified().toMSecsSinceEpoch() == json.value(mtimeKey).toVariant().toLongLong();
}

QString stripThemeVariant(const QString &theme)
{
    QString base = theme;
    for (const QLatin1String suffix : {QLatin1String("-Clear-Dark"), QLatin1String("-Clear-Light"),
                                       QLatin1String("-clear-dark"), QLatin1String("-clear-light"),
                                       QLatin1String("-Dark"), QLatin1String("-dark"),
                                       QLatin1String("-Light"), QLatin1String("-light")}) {
        if (base.endsWith(suffix) && base.size() > suffix.size()) {
            base.chop(suffix.size());
            break;
        }
    }
    return base;
}

} // namespace

QString ThemeIconCache::currentTheme()
{
    QString theme = QIcon::themeName();
    if (theme.isEmpty())
        theme = qEnvironmentVariable("QS_ICON_THEME");
    return theme.isEmpty() ? QStringLiteral("hicolor") : theme;
}

QStringList ThemeIconCache::themeSearchPaths()
{
    QStringList paths = QIcon::themeSearchPaths();
    const QString userIcons = QDir::homePath() + QStringLiteral("/.icons");
    if (!paths.contains(userIcons) && QDir(userIcons).exists())
        paths << userIcons;
    return paths;
}

bool ThemeIconCache::themeExists(const QString &theme)
{
    if (theme.isEmpty())
        return false;
    for (const QString &root : themeSearchPaths()) {
        if (QFileInfo::exists(root + QLatin1Char('/') + theme + QStringLiteral("/index.theme")))
            return true;
    }
    return false;
}

QString ThemeIconCache::resolveVariant(const QString &theme, bool dark)
{
    const QString trimmed = theme.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QLatin1String("hicolor"), Qt::CaseInsensitive) == 0)
        return trimmed;

    const QString base = stripThemeVariant(trimmed);

    QStringList candidates;
    if (dark) {
        candidates << (base + QStringLiteral("-Dark"))
                   << (base + QStringLiteral("-dark"));
    } else {
        candidates << (base + QStringLiteral("-Light"))
                   << (base + QStringLiteral("-light"))
                   << base;
    }

    for (const QString &candidate : std::as_const(candidates)) {
        if (themeExists(candidate))
            return candidate;
    }
    return trimmed;
}

QString ThemeIconCache::resolveStyle(const QString &theme, const QString &style, bool dark)
{
    const QString trimmed = theme.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QLatin1String("hicolor"), Qt::CaseInsensitive) == 0)
        return trimmed;

    const QString mode = style.trimmed().toLower();
    if (mode == QLatin1String("clear") || mode == QLatin1String("tinted")) {
        const QString base = stripThemeVariant(trimmed);
        const QStringList candidates = dark
            ? QStringList{base + QStringLiteral("-Clear-Dark"), base + QStringLiteral("-clear-dark")}
            : QStringList{base + QStringLiteral("-Clear-Light"), base + QStringLiteral("-clear-light")};
        for (const QString &candidate : candidates) {
            if (themeExists(candidate))
                return candidate;
        }
        return resolveVariant(trimmed, dark);
    }
    if (mode == QLatin1String("dark"))
        return resolveVariant(trimmed, true);
    return resolveVariant(trimmed, dark);
}

QString ThemeIconCache::cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/lerp/icons");
}

QString ThemeIconCache::themeDir(const QString &theme)
{
    return cacheRoot() + QLatin1Char('/') + cleanName(theme.isEmpty() ? QStringLiteral("hicolor") : theme);
}

QString ThemeIconCache::pngPath(const QString &theme, int px, const QString &name)
{
    return entryStem(theme, px, name) + QStringLiteral(".png");
}

QString ThemeIconCache::metaPath(const QString &theme, int px, const QString &name)
{
    return entryStem(theme, px, name) + QStringLiteral(".json");
}

ThemeIconCache::ThemeIndex::ThemeIndex(const QString &theme)
{
    const QStringList chain = themeChain(WacosIconStyle::baseTheme(theme));
    const QStringList roots = themeSearchPaths();

    // First index.theme in search order is the one QIconLoader reads.
    for (const QString &root : roots) {
        for (const QString &t : chain) {
            const QFileInfo info(root + QLatin1Char('/') + t + QStringLiteral("/index.theme"));
            if (info.isFile()) {
                m_indexPath = info.absoluteFilePath();
                m_indexMtime = info.lastModified().toMSecsSinceEpoch();
                break;
            }
        }
        if (!m_indexPath.isEmpty())
            break;
    }

    for (const QString &root : roots) {
        for (const QString &t : chain) {
            const QString dir = root + QLatin1Char('/') + t;
            if (!QFileInfo(dir).isDir())
                continue;
            QDirIterator it(dir, QDir::Files | QDir::NoDotAndDotDot,
                            QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
            while (it.hasNext()) {
                const QFileInfo info(it.next());
                if (info.fileName() == QLatin1String("index.theme") ||
                    info.fileName() == QLatin1String(".icon-theme.cache") || !validSuffix(info.suffix())) {
                    continue;
                }
                const QString key = stripVariant(info.completeBaseName());
                if (key.isEmpty())
                    continue;
                const qint64 mtime = info.lastModified().toMSecsSinceEpoch();
                auto &slot = m_sources[key];
                if (slot.first.isEmpty() || mtime > slot.second) {
                    slot.first = info.absoluteFilePath();
                    slot.second = mtime;
                }
            }
        }
    }
}

ThemeIconCache::SourceInfo ThemeIconCache::ThemeIndex::source(const QString &name) const
{
    SourceInfo info;
    if (const auto it = m_sources.constFind(name); it != m_sources.constEnd()) {
        info.path = it->first;
        info.mtime = it->second;
    }
    info.indexPath = m_indexPath;
    info.indexMtime = m_indexMtime;
    return info;
}

namespace {
ThemeIconCache::ClearRenderer g_clearRenderer = nullptr;
}

void ThemeIconCache::setClearRenderer(ClearRenderer renderer)
{
    g_clearRenderer = renderer;
}

bool ThemeIconCache::isPathIcon(const QString &name)
{
    return name.startsWith(QLatin1Char('/'));
}

bool ThemeIconCache::isThumbnailPath(const QString &path)
{
    if (!isPathIcon(path))
        return false;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.size() < 3)
        return false;
    static const QStringList sizes{QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large"),
                                   QStringLiteral("xx-large"), QStringLiteral("fail")};
    const QString &root = parts.at(parts.size() - 3);
    return (root == QLatin1String("thumbnails") || root == QLatin1String(".sh_thumbnails"))
        && sizes.contains(parts.at(parts.size() - 2));
}

int ThemeIconCache::clearThemeDark(const QString &theme)
{
    if (theme.endsWith(QLatin1String("-Clear-Dark"), Qt::CaseInsensitive))
        return 1;
    if (theme.endsWith(QLatin1String("-Clear-Light"), Qt::CaseInsensitive))
        return 0;
    return -1;
}

bool ThemeIconCache::render(const QString &theme, const QString &name, int px, const QString &png, const QString &meta,
                           QString *error, const ThemeIndex *index)
{
    auto fail = [&](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };

    if (theme.isEmpty() || name.isEmpty() || px <= 0)
        return fail(QStringLiteral("invalid icon request"));

    // A WacOS pseudo theme renders its base theme's icon, then restyles the pixels.
    WacosIconStyle::Spec wacos;
    const bool styled = WacosIconStyle::parse(theme, &wacos);
    const bool pathIcon = isPathIcon(name);
    // Thumbnails show the file itself: a light photo or page must not be darkened or glassed.
    const bool thumbnail = isThumbnailPath(name);
    const int clearDark = pathIcon && !thumbnail ? clearThemeDark(theme) : -1;
    std::unique_ptr<ThemeIndex> built;
    auto themeIndex = [&]() -> const ThemeIndex & {
        if (!index) {
            built = std::make_unique<ThemeIndex>(theme);
            index = built.get();
        }
        return *index;
    };
    // The themed file behind a styled icon tells documents (mimetypes context) from apps.
    const QString styledSource = styled && !pathIcon ? themeIndex().source(name).path : QString();
    QPixmap pixmap;
    if (pathIcon) {
        const QFileInfo file(name);
        if (!file.isFile())
            return fail(QStringLiteral("icon file not found: %1").arg(name));
        if (clearDark >= 0 && g_clearRenderer) {
            // Clear themes hold restyled app icons; a path icon gets the same treatment here.
            const QImage clear = g_clearRenderer(name, clearDark == 1);
            if (!clear.isNull())
                pixmap = QPixmap::fromImage(clear);
        }
        if (pixmap.isNull())
            pixmap = QIcon(name).pixmap(QSize(px, px), 1.0);
    } else {
        // Kept icons follow the style's light/dark appearance through the base theme's variant.
        const QString source = !styled ? theme
            : WacosIconStyle::keepsOwnStyle(name, styledSource) ? resolveVariant(wacos.base, wacos.dark) : wacos.base;
        QIcon::setThemeName(source);
        QIcon::setFallbackThemeName(QStringLiteral("hicolor"));
        QIcon icon = QIcon::fromTheme(name);
        if (icon.isNull())
            return fail(QStringLiteral("icon not found: %1").arg(name));
        pixmap = icon.pixmap(QSize(px, px), 1.0);
    }
    if (pixmap.isNull())
        return fail(QStringLiteral("icon has no pixmap: %1").arg(name));

    QImage image(px, px, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (pixmap.width() != px || pixmap.height() != px)
            pixmap = pixmap.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap((px - pixmap.width()) / 2, (px - pixmap.height()) / 2, pixmap);
    }
    if (styled && !thumbnail)
        WacosIconStyle::apply(image, wacos, name, styledSource);

    QString saveError;
    if (!FileUtils::savePngAtomic(image, png, &saveError))
        return fail(saveError);

    SourceInfo source = themeIndex().source(name);
    if (pathIcon) {
        // The file itself is the source: apps rewrite their icon files in place.
        source.path = name;
        source.mtime = QFileInfo(name).lastModified().toMSecsSinceEpoch();
    }
    QJsonObject json{
        {QStringLiteral("version"), kMetaVersion},
        {QStringLiteral("theme"), theme},
        {QStringLiteral("name"), name},
        {QStringLiteral("px"), px},
        {QStringLiteral("source"), source.path},
        {QStringLiteral("source_mtime"), source.mtime},
        {QStringLiteral("theme_index"), source.indexPath},
        {QStringLiteral("theme_index_mtime"), source.indexMtime},
        {QStringLiteral("generated"), QDateTime::currentMSecsSinceEpoch()},
    };
    QSaveFile out(meta);
    if (!out.open(QIODevice::WriteOnly))
        return fail(out.errorString());
    const QByteArray data = QJsonDocument(json).toJson(QJsonDocument::Compact) + '\n';
    if (out.write(data) != data.size() || !out.commit())
        return fail(out.errorString());
    return true;
}

bool ThemeIconCache::fresh(const QString &png, const QString &meta, const QString &theme, const QString &name, int px)
{
    const QFileInfo pngInfo(png);
    if (!pngInfo.isFile() || pngInfo.size() <= 0)
        return false;

    QFile file(meta);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject json = doc.object();
    if (json.value(QStringLiteral("version")).toInt() != kMetaVersion ||
        json.value(QStringLiteral("theme")).toString() != theme ||
        json.value(QStringLiteral("name")).toString() != name || json.value(QStringLiteral("px")).toInt() != px) {
        return false;
    }

    return mtimeMatches(json, QStringLiteral("theme_index"), QStringLiteral("theme_index_mtime")) &&
           mtimeMatches(json, QStringLiteral("source"), QStringLiteral("source_mtime"));
}
