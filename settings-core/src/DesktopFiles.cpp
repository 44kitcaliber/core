#include "DesktopFiles.h"

#include "FileUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>

#include <algorithm>

DesktopFiles::DesktopFiles(QObject *parent)
    : QObject(parent)
{
    m_watcher = new QFileSystemWatcher(this);
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(60);
    connect(m_debounce, &QTimer::timeout, this, &DesktopFiles::refresh);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { m_debounce->start(); });
}

void DesktopFiles::setPath(const QString &path)
{
    const QString clean = QDir::cleanPath(path);
    if (clean == m_path)
        return;
    m_path = clean;
    emit pathChanged();
    if (m_path.isEmpty())
        return;
    QDir().mkpath(m_path);
    refresh();
}

void DesktopFiles::watch()
{
    if (m_path.isEmpty())
        return;
    bool watching = false;
    for (const QString &path : m_watcher->directories()) {
        if (path == m_path)
            watching = true;
        else
            m_watcher->removePath(path);
    }
    if (!watching)
        m_watcher->addPath(m_path);
}

void DesktopFiles::refresh()
{
    scan();
    watch();
}

void DesktopFiles::scan()
{
    if (m_path.isEmpty())
        return;
    QDir dir(m_path);
    if (!dir.exists())
        return;

    QStringList names = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System
                                      | QDir::NoDotAndDotDot, QDir::NoSort);
    names.removeIf([](const QString &name) { return name.startsWith(QLatin1Char('.')); });

    std::sort(names.begin(), names.end(), [&dir](const QString &a, const QString &b) {
        const QFileInfo left(dir.filePath(a));
        const QFileInfo right(dir.filePath(b));
        if (left.isDir() != right.isDir())
            return left.isDir();
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    if (names.size() > 200)
        names = names.mid(0, 200);

    QVariantList out;
    for (const QString &name : names) {
        const QString full = dir.filePath(name);
        const QFileInfo info(full);
        const bool isDir = info.isDir();
        const QString kind = isDir ? QStringLiteral("Folder")
            : (FileUtils::isImageSuffix(info.suffix()) ? QStringLiteral("Image") : QStringLiteral("File"));
        out << QVariantMap{
            {QStringLiteral("name"), name},
            {QStringLiteral("path"), full},
            {QStringLiteral("isDir"), isDir},
            {QStringLiteral("isApp"), name.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)},
            {QStringLiteral("isLink"), info.isSymLink()},
            {QStringLiteral("kind"), kind},
        };
    }
    if (out == m_entries)
        return;
    m_entries = out;
    emit entriesChanged();
}

QString DesktopFiles::uniqueName(const QString &base) const
{
    const QDir dir(m_path);
    QString name = base;
    for (int n = 2; dir.exists(name); ++n)
        name = base + QLatin1Char(' ') + QString::number(n);
    return name;
}

QString DesktopFiles::newFolder()
{
    if (m_path.isEmpty())
        return {};
    const QString name = uniqueName(QStringLiteral("untitled folder"));
    if (!QDir(m_path).mkdir(name))
        return {};
    refresh();
    return m_path + QLatin1Char('/') + name;
}

bool DesktopFiles::rename(const QString &oldPath, const QString &name)
{
    const QString clean = name.trimmed();
    if (clean.isEmpty() || clean.contains(QLatin1Char('/')))
        return false;
    const QString target = m_path + QLatin1Char('/') + clean;
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink())
        return false;
    if (!QFile::rename(oldPath, target))
        return false;
    refresh();
    return true;
}

bool DesktopFiles::combine(const QString &first, const QString &second)
{
    const QString name = uniqueName(QStringLiteral("New Folder"));
    if (!QDir(m_path).mkdir(name))
        return false;
    const QString folder = m_path + QLatin1Char('/') + name;
    if (!FileUtils::movePath(first, folder + QLatin1Char('/') + QFileInfo(first).fileName())
        || !FileUtils::movePath(second, folder + QLatin1Char('/') + QFileInfo(second).fileName())) {
        refresh();
        return false;
    }
    refresh();
    return true;
}

bool DesktopFiles::moveInto(const QStringList &paths, const QString &folder)
{
    const QFileInfo destination(folder);
    if (!destination.isDir())
        return false;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (info.absoluteFilePath() == destination.absoluteFilePath()
            || info.absolutePath() == destination.absoluteFilePath())
            continue;
        const QString target = folder + QLatin1Char('/') + info.fileName();
        if (!FileUtils::movePath(path, target)) {
            refresh();
            return false;
        }
    }
    refresh();
    return true;
}

bool DesktopFiles::copyInto(const QStringList &paths, const QString &folder)
{
    const QFileInfo destination(folder);
    if (!destination.isDir())
        return false;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() && !info.isSymLink())
            continue;
        if (info.absoluteFilePath() == destination.absoluteFilePath())
            continue;
        QString name = info.fileName();
        QString target = folder + QLatin1Char('/') + name;
        if (QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
            const QString base = info.isDir() ? name : info.completeBaseName();
            const QString ext = (!info.isDir() && !info.suffix().isEmpty())
                ? QLatin1Char('.') + info.suffix() : QString();
            for (int n = 1; n < 1000; ++n) {
                const QString cand = (n == 1)
                    ? QStringLiteral("%1 copy%2").arg(base, ext)
                    : QStringLiteral("%1 copy %2%3").arg(base).arg(n).arg(ext);
                target = folder + QLatin1Char('/') + cand;
                if (!QFileInfo::exists(target) && !QFileInfo(target).isSymLink())
                    break;
            }
        }
        if (!FileUtils::copyPath(path, target)) {
            refresh();
            return false;
        }
    }
    refresh();
    return true;
}

QString DesktopFiles::desktopIcon(const QString &path) const
{
    return FileUtils::readIniSection(path, QStringLiteral("[Desktop Entry]"))
        .value(QStringLiteral("Icon"));
}
