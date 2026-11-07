#include "Brightness.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace {

QString backlightRoot()
{
    const QString override = qEnvironmentVariable("LERP_BACKLIGHT_ROOT");
    return override.isEmpty() ? QStringLiteral("/sys/class/backlight") : override;
}

std::optional<int> parseInt(const QByteArray &contents)
{
    bool ok = false;
    const int value = QString::fromUtf8(contents).trimmed().toInt(&ok, 10);
    return ok ? std::optional<int>(value) : std::nullopt;
}

std::optional<int> readIntFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return parseInt(file.readAll());
}

// Nearest integer, halves away from zero, clamped to [0, 100].
int percentForLevel(int level, int maximum)
{
    const double rounded = std::floor(double(level) * 100.0 / double(maximum) + 0.5);
    return static_cast<int>(std::clamp(rounded, 0.0, 100.0));
}

} // namespace

Brightness::Brightness(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_coalesce(new QTimer(this))
{
    m_coalesce->setSingleShot(true);
    m_coalesce->setInterval(50);

    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &Brightness::readBacklight);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, m_coalesce, qOverload<>(&QTimer::start));
    connect(m_coalesce, &QTimer::timeout, this, &Brightness::readBacklight);

    readBacklight();
}

bool Brightness::available() const
{
    return m_available;
}

QString Brightness::device() const
{
    return m_device;
}

int Brightness::percent() const
{
    return m_percent;
}

qreal Brightness::value() const
{
    return static_cast<qreal>(m_percent) / 100.0;
}

void Brightness::refresh()
{
    readBacklight();
}

void Brightness::readBacklight()
{
    bool available = false;
    QString device;
    int percent = 0;

    const QString root = backlightRoot();
    if (QFileInfo(root).isDir()) {
        const QDir rootDir(root);
        QStringList candidates =
            rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::NoSort);
        candidates.sort(Qt::CaseSensitive);

        for (const QString &candidate : std::as_const(candidates)) {
            const QString path = rootDir.filePath(candidate);
            const auto maximum = readIntFile(path + QStringLiteral("/max_brightness"));
            if (!maximum || *maximum <= 0)
                continue;

            QFile actual(path + QStringLiteral("/actual_brightness"));
            // Malformed actual_brightness rejects the device; only fall back if open fails.
            const auto level = actual.open(QIODevice::ReadOnly)
                ? parseInt(actual.readAll())
                : readIntFile(path + QStringLiteral("/brightness"));
            if (!level || *level < 0)
                continue;

            available = true;
            device = candidate;
            percent = percentForLevel(*level, *maximum);
            break;
        }
    }

    const bool notify = m_available != available || m_device != device || m_percent != percent;
    m_available = available;
    m_device = device;
    m_percent = percent;

    armWatch();

    if (notify)
        emit changed();
}

void Brightness::armWatch()
{
    const QStringList watched = m_watcher->directories() + m_watcher->files();
    if (!watched.isEmpty())
        m_watcher->removePaths(watched);

    const QString root = backlightRoot();
    m_watcher->addPath(root);
    if (!m_available)
        return;

    const QDir deviceDir(QDir(root).filePath(m_device));
    for (const QString &attr : {QStringLiteral("brightness"),
                                QStringLiteral("actual_brightness"),
                                QStringLiteral("max_brightness")}) {
        const QString path = deviceDir.filePath(attr);
        if (QFileInfo::exists(path))
            m_watcher->addPath(path);
    }
}
