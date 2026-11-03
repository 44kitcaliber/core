#include "SettingsMigration.h"

#include "Defaults.h"

#include <QJsonValue>
#include <QMetaType>

namespace SettingsCore {
namespace SettingsMigration {

bool glassBool(const QString &key, const QVariant &value, bool *wasBool)
{
    const bool valueIsBool = value.userType() == QMetaType::Bool;
    if (wasBool)
        *wasBool = valueIsBool;

    const bool optOut = key == QLatin1String("enabled")
                        || key == QLatin1String("blurEnabled")
                        || key == QLatin1String("liveWindows");
    if (optOut)
        return !valueIsBool || value.toBool();
    return valueIsBool && value.toBool();
}

QJsonObject migrateDocument(const QJsonObject &raw, bool *changed)
{
    QJsonObject result = raw;

    const int schemaVersion = Defaults::instance().schemaVersion();
    const QJsonValue storedVersion = raw.value(QStringLiteral("_version"));
    const bool hasVersion = storedVersion.isDouble();
    if (!hasVersion || storedVersion.toInt(0) < schemaVersion) {
        if (changed)
            *changed = true;
    }
    result.insert(QStringLiteral("_version"), schemaVersion);

    return result;
}

} // namespace SettingsMigration
} // namespace SettingsCore
