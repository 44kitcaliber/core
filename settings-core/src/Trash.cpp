#include "Trash.h"

#include "FileUtils.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

Trash::Trash(QObject *parent)
    : QObject(parent)
{
    m_root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/Trash");
    m_files = m_root + QStringLiteral("/files");
    m_info = m_root + QStringLiteral("/info");
    QDir().mkpath(m_files);
    QDir().mkpath(m_info);

    m_watcher = new QFileSystemWatcher(this);
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(60);
    connect(m_debounce, &QTimer::timeout, this, [this] {
        update();
        if (!m_watcher->directories().contains(m_files))
            m_watcher->addPath(m_files);
    });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { m_debounce->start(); });
    m_watcher->addPath(m_files);
    update();
}

void Trash::refresh() { update(); }

void Trash::update()
{
    const bool full = !QDir(m_files)
        .entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)
        .isEmpty();
    if (full == m_full)
        return;
    m_full = full;
    emit changed();
}

QString Trash::uniqueName(const QString &base) const
{
    const QDir dir(m_files);
    QString name = base;
    int number = 1;
    while (dir.exists(name) || QFile::exists(m_info + QLatin1Char('/') + name
                                               + QStringLiteral(".trashinfo"))) {
        name = base + QLatin1Char('.') + QString::number(number++);
    }
    return name;
}

bool Trash::writeInfo(const QString &name, const QString &source)
{
    QSaveFile file(m_info + QLatin1Char('/') + name + QStringLiteral(".trashinfo"));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray encoded = QUrl::toPercentEncoding(source, "/");
    const QString date = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
    const QByteArray contents = "[Trash Info]\nPath=" + encoded
        + "\nDeletionDate=" + date.toUtf8() + "\n";
    return file.write(contents) == contents.size() && file.commit();
}

bool Trash::trash(const QStringList &paths)
{
    if (paths.isEmpty())
        return true;
    QDir().mkpath(m_files);
    QDir().mkpath(m_info);
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists() && !info.isSymLink())
            return false;
        const QString src = info.absoluteFilePath();
        const QString name = uniqueName(info.fileName());
        const QString dest = m_files + QLatin1Char('/') + name;
        if (!FileUtils::movePath(src, dest)) {
            update();
            return false;
        }
        if (!writeInfo(name, src)) {
            // Roll back so no orphan stays in files/ without a .trashinfo record.
            FileUtils::movePath(dest, src);
            update();
            return false;
        }
    }
    update();
    return true;
}

bool Trash::empty()
{
    QDir files(m_files);
    QDir info(m_info);
    if (files.exists() && !files.removeRecursively())
        return false;
    if (info.exists() && !info.removeRecursively())
        return false;
    QDir().mkpath(m_files);
    QDir().mkpath(m_info);
    if (!m_watcher->directories().contains(m_files))
        m_watcher->addPath(m_files);
    update();
    return true;
}
