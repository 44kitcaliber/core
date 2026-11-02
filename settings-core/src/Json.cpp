#include "Json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QStringList>

namespace SettingsCore {
namespace {

QString encodeScalar(const QJsonValue &value)
{
    const QByteArray wrapped =
        QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    // Strip the surrounding [...] from the single-element array.
    return QString::fromUtf8(wrapped.mid(1, wrapped.size() - 2));
}

void writeValue(QString &out, const QJsonValue &value, int indent, int level);

void writeObject(QString &out, const QJsonObject &object, int indent, int level)
{
    if (object.isEmpty()) {
        out += QLatin1String("{}");
        return;
    }

    out += QLatin1String("{\n");
    const QString pad(qsizetype(indent) * (level + 1), QLatin1Char(' '));
    const QStringList keys = object.keys();
    for (int i = 0; i < keys.size(); ++i) {
        out += pad;
        out += encodeScalar(keys.at(i));
        out += QLatin1String(": ");
        writeValue(out, object.value(keys.at(i)), indent, level + 1);
        if (i + 1 < keys.size())
            out += QLatin1Char(',');
        out += QLatin1Char('\n');
    }

    out += QString(qsizetype(indent) * level, QLatin1Char(' '));
    out += QLatin1Char('}');
}

void writeArray(QString &out, const QJsonArray &array, int indent, int level)
{
    if (array.isEmpty()) {
        out += QLatin1String("[]");
        return;
    }

    out += QLatin1String("[\n");
    const QString pad(qsizetype(indent) * (level + 1), QLatin1Char(' '));
    for (int i = 0; i < array.size(); ++i) {
        out += pad;
        writeValue(out, array.at(i), indent, level + 1);
        if (i + 1 < array.size())
            out += QLatin1Char(',');
        out += QLatin1Char('\n');
    }

    out += QString(qsizetype(indent) * level, QLatin1Char(' '));
    out += QLatin1Char(']');
}

void writeValue(QString &out, const QJsonValue &value, int indent, int level)
{
    if (value.isObject())
        writeObject(out, value.toObject(), indent, level);
    else if (value.isArray())
        writeArray(out, value.toArray(), indent, level);
    else
        out += encodeScalar(value);
}

} // namespace

QString toJson(const QJsonObject &object, int indent)
{
    QString out;
    writeObject(out, object, indent < 0 ? 0 : indent, 0);
    out += QLatin1Char('\n');
    return out;
}

bool readJsonObject(const QString &filePath, QJsonObject *object, QString *error)
{
    *object = QJsonObject();
    error->clear();

    QFile file(filePath);
    if (!file.exists())
        return false;
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        *error = QStringLiteral("%1 at offset %2")
                     .arg(parseError.errorString())
                     .arg(parseError.offset);
        return false;
    }
    if (!document.isObject()) {
        *error = QStringLiteral("top-level JSON value is not an object");
        return false;
    }

    *object = document.object();
    return true;
}

bool writeJsonObject(const QString &filePath, const QJsonObject &object,
                     QString *error, QByteArray *writtenBytes)
{
    error->clear();

    const QString dir = QFileInfo(filePath).absolutePath();
    if (!QDir().mkpath(dir)) {
        *error = QStringLiteral("cannot create %1").arg(dir);
        return false;
    }

    const QByteArray bytes = toJson(object).toUtf8();
    QSaveFile file(filePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = file.errorString();
        return false;
    }
    if (file.write(bytes) != bytes.size()) {
        *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        *error = file.errorString();
        return false;
    }

    if (writtenBytes)
        *writtenBytes = bytes;
    return true;
}

QString nearestExistingDir(const QString &filePath)
{
    QString dir = QFileInfo(filePath).absolutePath();
    while (!dir.isEmpty() && !QFileInfo::exists(dir)) {
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent == dir)
            break;
        dir = parent;
    }
    return (!dir.isEmpty() && QFileInfo(dir).isDir()) ? dir : QString();
}

} // namespace SettingsCore
