#include "AtomicFile.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

AtomicFile::AtomicFile(QObject *parent)
    : QObject(parent) {}

bool AtomicFile::write(const QString &path, const QString &contents)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    const QByteArray data = contents.toUtf8();
    return file.open(QIODevice::WriteOnly)
        && file.write(data) == data.size()
        && file.commit();
}
