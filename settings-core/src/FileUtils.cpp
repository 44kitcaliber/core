#include "FileUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageWriter>
#include <QSaveFile>
#include <QSet>

namespace FileUtils {

bool isImageSuffix(const QString &suffix)
{
    static const QSet<QString> suffixes = {
        QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("png"),
        QStringLiteral("webp"), QStringLiteral("gif"),  QStringLiteral("bmp"),
        QStringLiteral("tif"),  QStringLiteral("tiff"), QStringLiteral("avif"),
        QStringLiteral("heic"),
    };
    return suffixes.contains(suffix.toLower());
}

bool movePath(const QString &source, const QString &target)
{
    const QFileInfo info(source);
    if (!info.exists() && !info.isSymLink())
        return false;
    if (QFile::rename(source, target))
        return true;
    // Check symlink before directory: a symlink to a directory must move as a link.
    if (info.isSymLink())
        return QFile::link(info.symLinkTarget(), target) && QFile::remove(source);
    if (info.isDir()) {
        if (!QDir().mkpath(target))
            return false;
        const QDir dir(source);
        const QStringList entries = dir.entryList(QDir::AllEntries | QDir::Hidden
                                                  | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            if (!movePath(dir.filePath(entry), target + QLatin1Char('/') + entry))
                return false;
        }
        return QDir(source).removeRecursively();
    }
    return QFile::copy(source, target) && QFile::remove(source);
}

bool copyPath(const QString &source, const QString &target)
{
    const QFileInfo info(source);
    if (!info.exists() && !info.isSymLink())
        return false;
    if (info.isSymLink())
        return QFile::link(info.symLinkTarget(), target);
    if (info.isDir()) {
        if (!QDir().mkpath(target))
            return false;
        const QDir dir(source);
        const QStringList entries = dir.entryList(QDir::AllEntries | QDir::Hidden
                                                  | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            if (!copyPath(dir.filePath(entry), target + QLatin1Char('/') + entry))
                return false;
        }
        return true;
    }
    return QFile::copy(source, target);
}

bool savePngAtomic(const QImage &image, const QString &targetPath, QString *error)
{
    const QString dir = QFileInfo(targetPath).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QStringLiteral("cannot create dir: %1").arg(dir);
        return false;
    }

    QSaveFile out(targetPath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = out.errorString();
        return false;
    }

    QImageWriter writer(&out, QByteArrayLiteral("png"));
    if (!writer.write(image)) {
        const QString msg = writer.errorString();
        out.cancelWriting();
        if (error)
            *error = msg;
        return false;
    }
    if (!out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    return true;
}

QHash<QString, QString> readIniSection(const QString &filePath, const QString &sectionHeader,
                                       Qt::CaseSensitivity cs)
{
    QHash<QString, QString> keys;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return keys;

    bool inSection = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('['))) {
            inSection = line.compare(sectionHeader, cs) == 0;
            continue;
        }
        if (!inSection)
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq > 0) {
            QString key = line.left(eq).trimmed();
            if (cs == Qt::CaseInsensitive)
                key = key.toLower();
            keys.insert(key, line.mid(eq + 1).trimmed());
        }
    }
    return keys;
}

} // namespace FileUtils
