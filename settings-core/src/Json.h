#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace SettingsCore {

// Deterministic two-space indented JSON (sorted QJsonObject keys).
QString toJson(const QJsonObject &object, int indent = 2);

bool readJsonObject(const QString &filePath, QJsonObject *object, QString *error);
bool writeJsonObject(const QString &filePath, const QJsonObject &object,
                     QString *error, QByteArray *writtenBytes = nullptr);
QString nearestExistingDir(const QString &filePath);

} // namespace SettingsCore
