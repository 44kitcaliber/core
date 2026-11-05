#include "PathInfo.h"

#include "FileUtils.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMimeDatabase>
#include <QMimeType>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QtEndian>

namespace {

constexpr int kLargeSize = 256;
constexpr int kMaxRunning = 2;
constexpr int kTimeoutMs = 20000;

const char *const kSizeDirs[] = {"xx-large", "x-large", "large", "normal"};

QString cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
           + QStringLiteral("/thumbnails");
}

QString mtimeString(const QFileInfo &fi)
{
    return QString::number(fi.lastModified().toSecsSinceEpoch());
}

QByteArray inflateZlib(const QByteArray &z)
{
    // qUncompress expects a 4-byte big-endian size hint before the zlib stream.
    QByteArray framed(4, '\0');
    qToBigEndian<quint32>(quint32(z.size()) * 8 + 64, framed.data());
    return qUncompress(framed + z);
}

QStringList splitExec(const QString &exec)
{
    QStringList out;
    QString cur;
    bool any = false;
    QChar quote;
    for (int i = 0; i < exec.size(); ++i) {
        const QChar c = exec.at(i);
        if (!quote.isNull()) {
            if (c == quote) {
                quote = QChar();
            } else if (c == QLatin1Char('\\') && quote == QLatin1Char('"') && i + 1 < exec.size()) {
                cur += exec.at(++i);
            } else {
                cur += c;
            }
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            quote = c;
            any = true;
        } else if (c == QLatin1Char('\\') && i + 1 < exec.size()) {
            cur += exec.at(++i);
            any = true;
        } else if (c.isSpace()) {
            if (any || !cur.isEmpty())
                out << cur;
            cur.clear();
            any = false;
        } else {
            cur += c;
            any = true;
        }
    }
    if (any || !cur.isEmpty())
        out << cur;
    return out;
}

QString saveThumbnail(const QString &tmp, const QString &path, const QString &mime)
{
    QImage image(tmp);
    if (image.isNull())
        return {};
    if (image.width() > kLargeSize || image.height() > kLargeSize)
        image = image.scaled(kLargeSize, kLargeSize, Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    const QFileInfo fi(path);
    image.setText(QStringLiteral("Thumb::URI"), PathInfo::fileUri(path));
    image.setText(QStringLiteral("Thumb::MTime"), mtimeString(fi));
    image.setText(QStringLiteral("Thumb::Size"), QString::number(fi.size()));
    image.setText(QStringLiteral("Thumb::Mimetype"), mime);
    image.setText(QStringLiteral("Software"), QStringLiteral("Lerp"));
    const QString target = cacheRoot() + QStringLiteral("/large/")
                           + PathInfo::thumbnailKey(path) + QStringLiteral(".png");
    return FileUtils::savePngAtomic(image, target) ? target : QString();
}

} // namespace

QString PathInfo::pngText(const QString &file, const QString &key)
{
    // QImageReader::text() splits keys at ':', breaking "Thumb::URI" and "Thumb::MTime".
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.read(8) != QByteArray("\x89PNG\r\n\x1a\n", 8))
        return {};
    const QByteArray want = key.toLatin1();
    while (!f.atEnd()) {
        const QByteArray head = f.read(8);
        if (head.size() != 8)
            break;
        const quint32 len = qFromBigEndian<quint32>(head.constData());
        const QByteArray type = head.mid(4, 4);
        if (type == "IDAT" || type == "IEND" || len > (1u << 20))
            break;
        const QByteArray data = f.read(len);
        f.skip(4); // CRC
        if (data.size() != int(len))
            break;
        const int nul = data.indexOf('\0');
        if (nul <= 0 || data.left(nul) != want)
            continue;
        if (type == "tEXt")
            return QString::fromLatin1(data.mid(nul + 1));
        if (type == "zTXt" && nul + 1 < data.size() && data.at(nul + 1) == 0)
            return QString::fromLatin1(inflateZlib(data.mid(nul + 2)));
        if (type == "iTXt" && nul + 2 < data.size()) {
            // keyword \0 compression-flag method language \0 translated \0 text
            const int lang = data.indexOf('\0', nul + 3);
            const int translated = lang < 0 ? -1 : data.indexOf('\0', lang + 1);
            if (translated >= 0) {
                const QByteArray text = data.mid(translated + 1);
                return QString::fromUtf8(data.at(nul + 1) == 1 ? inflateZlib(text) : text);
            }
        }
    }
    return {};
}

PathInfo::PathInfo(QObject *parent)
    : QObject(parent)
{
}

PathInfo::~PathInfo() = default;

QString PathInfo::fileUri(const QString &path)
{
    // Match g_filename_to_uri() escaping so cache keys match GIO/Nautilus.
    const QByteArray raw = QFile::encodeName(QFileInfo(path).absoluteFilePath());
    return QStringLiteral("file://")
           + QString::fromLatin1(raw.toPercentEncoding(QByteArrayLiteral("-._~!$&'()*+,;=:@/")));
}

QString PathInfo::thumbnailKey(const QString &path)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(fileUri(path).toUtf8(), QCryptographicHash::Md5).toHex());
}

QString PathInfo::sharedThumbnail(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.isFile())
        return {};
    const QString root = cacheRoot();
    const QString name = thumbnailKey(path) + QStringLiteral(".png");
    const QString want = mtimeString(fi);
    for (const char *dir : kSizeDirs) {
        const QString candidate = root + QLatin1Char('/') + QLatin1String(dir)
                                  + QLatin1Char('/') + name;
        if (QFileInfo::exists(candidate) && pngText(candidate, QStringLiteral("Thumb::MTime")) == want)
            return candidate;
    }
    return {};
}

QList<PathInfo::Thumbnailer> PathInfo::thumbnailers()
{
    QList<Thumbnailer> out;
    QSet<QString> seen; // first directory wins for duplicate file names
    const QStringList dirs =
        QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString &base : dirs) {
        QDir dir(base + QStringLiteral("/thumbnailers"));
        const QStringList files =
            dir.entryList({QStringLiteral("*.thumbnailer")}, QDir::Files, QDir::Name);
        for (const QString &file : files) {
            if (seen.contains(file))
                continue;
            seen.insert(file);
            const QHash<QString, QString> keys =
                FileUtils::readIniSection(dir.filePath(file), QStringLiteral("[Thumbnailer Entry]"));
            const QString exec = keys.value(QStringLiteral("Exec"));
            const QString tryExec = keys.value(QStringLiteral("TryExec"));
            if (exec.isEmpty())
                continue;
            if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty()
                && !QFileInfo(tryExec).isExecutable())
                continue;
            Thumbnailer t;
            t.exec = exec;
            for (const QString &m : keys.value(QStringLiteral("MimeType")).split(QLatin1Char(';'))) {
                const QString trimmed = m.trimmed();
                if (!trimmed.isEmpty())
                    t.mimeTypes << trimmed;
            }
            out << t;
        }
    }
    return out;
}

QStringList PathInfo::expandExec(const QString &exec, const QString &input,
                                 const QString &output, int size)
{
    QStringList args = splitExec(exec);
    for (QString &arg : args) {
        QString expanded;
        for (int i = 0; i < arg.size(); ++i) {
            if (arg.at(i) != QLatin1Char('%') || i + 1 >= arg.size()) {
                expanded += arg.at(i);
                continue;
            }
            switch (arg.at(++i).unicode()) {
            case 'i': expanded += input; break;
            case 'u': expanded += fileUri(input); break;
            case 'o': expanded += output; break;
            case 's': expanded += QString::number(size); break;
            case '%': expanded += QLatin1Char('%'); break;
            }
        }
        arg = expanded;
    }
    return args;
}

QVariantMap PathInfo::info(const QString &path) const
{
    const QFileInfo fi(path);
    if (!fi.exists()) {
        return {
            {QStringLiteral("path"), path},
            {QStringLiteral("kind"), QStringLiteral("x")},
        };
    }
    if (fi.isDir()) {
        return {
            {QStringLiteral("path"), path},
            {QStringLiteral("kind"), QStringLiteral("d")},
            {QStringLiteral("mime"), QStringLiteral("inode/directory")},
            {QStringLiteral("icon"), QStringLiteral("folder")},
        };
    }
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(fi);
    return {
        {QStringLiteral("path"), path},
        {QStringLiteral("kind"), QStringLiteral("f")},
        {QStringLiteral("mime"), mime.name()},
        {QStringLiteral("icon"), mime.iconName()},
        {QStringLiteral("genericIcon"), mime.genericIconName()},
        {QStringLiteral("thumb"), sharedThumbnail(path)},
    };
}

void PathInfo::requestThumbnail(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.isFile() || m_inFlight.contains(path) || m_failed.contains(path))
        return;
    const QString existing = sharedThumbnail(path);
    if (!existing.isEmpty()) {
        emit thumbnailReady(path, existing);
        return;
    }
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(fi);
    Job job;
    job.path = path;
    job.mime = mime.name();
    for (const Thumbnailer &t : thumbnailers()) {
        for (const QString &m : t.mimeTypes) {
            if (mime.inherits(m)
                || (m.endsWith(QLatin1String("/*")) && mime.name().startsWith(m.chopped(1)))) {
                job.candidates << t.exec;
                break;
            }
        }
    }
    if (job.candidates.isEmpty()) {
        m_failed.insert(path);
        return;
    }
    m_inFlight.insert(path);
    m_queue << job;
    pump();
}

void PathInfo::pump()
{
    while (m_running < kMaxRunning && !m_queue.isEmpty())
        startJob(m_queue.takeFirst());
}

void PathInfo::startJob(Job job)
{
    const QString dir = cacheRoot() + QStringLiteral("/large");
    QDir().mkpath(dir);
    const QString tmp = dir + QStringLiteral("/.lerp-") + thumbnailKey(job.path)
                        + QStringLiteral(".tmp.png");
    QFile::remove(tmp);
    const QStringList argv = expandExec(job.candidates.takeFirst(), job.path, tmp, kLargeSize);
    if (argv.isEmpty()) {
        finishJob(nullptr, job, tmp, false);
        return;
    }
    auto *process = new QProcess(this);
    process->setProgram(argv.first());
    process->setArguments(argv.mid(1));
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    ++m_running;
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process]() { process->kill(); });
    connect(process, &QProcess::finished, this,
            [this, process, job, tmp](int code, QProcess::ExitStatus status) {
                finishJob(process, job, tmp, status == QProcess::NormalExit && code == 0);
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, job, tmp](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart)
                    finishJob(process, job, tmp, false);
            });
    timeout->start(kTimeoutMs);
    process->start();
}

void PathInfo::finishJob(QProcess *process, const Job &job, const QString &tmp, bool ok)
{
    if (process) {
        --m_running;
        process->disconnect(this);
        process->deleteLater();
    }
    const QString saved = ok ? saveThumbnail(tmp, job.path, job.mime) : QString();
    QFile::remove(tmp);
    if (saved.isEmpty() && !job.candidates.isEmpty()) {
        startJob(job);
        return;
    }
    m_inFlight.remove(job.path);
    if (saved.isEmpty())
        m_failed.insert(job.path);
    else
        emit thumbnailReady(job.path, saved);
    pump();
}
