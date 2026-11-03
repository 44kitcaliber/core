#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariant>

namespace SettingsCore {
namespace SettingsMigration {

// Strict glass bool policy: `enabled`, `blurEnabled` and `liveWindows` default
// on unless the value is bool false; the remaining glass bools are on only when
// the value is bool true. When non-null, `*wasBool` reports whether the input
// was an actual bool.
bool glassBool(const QString &key, const QVariant &value, bool *wasBool = nullptr);

// Stamps `_version` to the current schema version; sets `*changed` when a
// rewrite is needed.
QJsonObject migrateDocument(const QJsonObject &raw, bool *changed);

} // namespace SettingsMigration
} // namespace SettingsCore
