#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>
#include <QTemporaryDir>
#include <QVariant>

// A temporary XDG_CONFIG_HOME for one test. SettingsStore reads the variable
// when it is constructed, so construct the fixture first.
class StoreFixture
{
public:
    StoreFixture()
    {
        m_hadVariable = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
        m_oldValue = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", m_dir.path().toLocal8Bit());
    }

    ~StoreFixture()
    {
        if (m_hadVariable)
            qputenv("XDG_CONFIG_HOME", m_oldValue);
        else
            qunsetenv("XDG_CONFIG_HOME");
    }

    StoreFixture(const StoreFixture &) = delete;
    StoreFixture &operator=(const StoreFixture &) = delete;

    bool isValid() const { return m_dir.isValid(); }
    QString root() const { return m_dir.path(); }
    QString shellDir() const { return root() + QStringLiteral("/lerp"); }
    QString configPath() const { return shellDir() + QStringLiteral("/config.json"); }

    QString monitorPath(const QString &name) const
    {
        return shellDir() + QStringLiteral("/monitors/") + name
            + QStringLiteral("/config.json");
    }

    static bool writeBytes(const QString &path, const QByteArray &bytes)
    {
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            return false;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        return file.write(bytes) == bytes.size();
    }

    static bool writeJson(const QString &path, const QJsonObject &object)
    {
        return writeBytes(path,
                          QJsonDocument(object).toJson(QJsonDocument::Indented));
    }

    static QJsonObject readJson(const QString &path, QString *error = nullptr)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = file.errorString();
            return {};
        }
        QJsonParseError parseError;
        const QJsonDocument document =
            QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            if (error)
                *error = parseError.errorString();
            return {};
        }
        if (error)
            error->clear();
        return document.object();
    }

private:
    QTemporaryDir m_dir;
    QByteArray m_oldValue;
    bool m_hadVariable = false;
};

inline QString variantTypeName(const QVariant &value)
{
    switch (value.typeId()) {
    case QMetaType::Bool:
        return QStringLiteral("bool");
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::Long:
    case QMetaType::ULong:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
        return QStringLiteral("number");
    case QMetaType::QString:
        return QStringLiteral("string");
    case QMetaType::QVariantList:
        return QStringLiteral("array");
    case QMetaType::QVariantMap:
        return QStringLiteral("object");
    default:
        return QStringLiteral("other");
    }
}

inline QString jsonTypeName(const QJsonValue &value)
{
    if (value.isBool())
        return QStringLiteral("bool");
    if (value.isDouble())
        return QStringLiteral("number");
    if (value.isString())
        return QStringLiteral("string");
    if (value.isArray())
        return QStringLiteral("array");
    if (value.isObject())
        return QStringLiteral("object");
    if (value.isNull())
        return QStringLiteral("null");
    return QStringLiteral("other");
}
