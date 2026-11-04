#include <QtTest>

#include "SettingsMigration.h"

#include <QJsonObject>
#include <QVariantMap>

using namespace SettingsCore;

class TestSettingsMigration : public QObject
{
    Q_OBJECT

private slots:
    void glassBoolPolicy();
    void documentVersionStamp();
    void documentIdempotence();
};

void TestSettingsMigration::glassBoolPolicy()
{
    bool wasBool = true;
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("enabled"), QStringLiteral("nope"), &wasBool), true);
    QCOMPARE(wasBool, false);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("enabled"), false, &wasBool), false);
    QCOMPARE(wasBool, true);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("blurEnabled"), 0), true);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("blurEnabled"), false), false);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("liveWindows"), QStringLiteral("false")), true);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("liveWindows"), false), false);

    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("reduceTransparency"), 1, &wasBool), false);
    QCOMPARE(wasBool, false);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("reduceTransparency"), true, &wasBool), true);
    QCOMPARE(wasBool, true);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("liveWallpaper"), QStringLiteral("yes")), false);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("liveWallpaper"), true), true);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("debug"), QVariantMap{{QStringLiteral("a"), 1}}), false);
    QCOMPARE(SettingsMigration::glassBool(QStringLiteral("debug"), true), true);
}

void TestSettingsMigration::documentVersionStamp()
{
    bool changed = false;
    QJsonObject out = SettingsMigration::migrateDocument(QJsonObject(), &changed);
    QCOMPARE(changed, true);
    QCOMPARE(out.value(QStringLiteral("_version")).toInt(), 4);

    changed = false;
    out = SettingsMigration::migrateDocument(
        QJsonObject{{QStringLiteral("_version"), QStringLiteral("3")}}, &changed);
    QCOMPARE(changed, true);
    QCOMPARE(out.value(QStringLiteral("_version")).toInt(), 4);

    changed = false;
    out = SettingsMigration::migrateDocument(
        QJsonObject{{QStringLiteral("_version"), 3}}, &changed);
    QCOMPARE(changed, true);
    QCOMPARE(out.value(QStringLiteral("_version")).toInt(), 4);

    changed = false;
    out = SettingsMigration::migrateDocument(
        QJsonObject{{QStringLiteral("_version"), 4}}, &changed);
    QCOMPARE(changed, false);
    QCOMPARE(out.value(QStringLiteral("_version")).toInt(), 4);

    changed = false;
    out = SettingsMigration::migrateDocument(
        QJsonObject{{QStringLiteral("_version"), 5}}, &changed);
    QCOMPARE(changed, false);
    QCOMPARE(out.value(QStringLiteral("_version")).toInt(), 4);

    // Only sets *changed, never resets it.
    changed = true;
    SettingsMigration::migrateDocument(
        QJsonObject{{QStringLiteral("_version"), 4}}, &changed);
    QCOMPARE(changed, true);
}

void TestSettingsMigration::documentIdempotence()
{
    const QJsonObject stable{
        {QStringLiteral("_version"), 4},
        {QStringLiteral("glass"),
         QJsonObject{{QStringLiteral("enabled"), false},
                     {QStringLiteral("style"), QStringLiteral("frost")}}},
        {QStringLiteral("userNote"), QStringLiteral("keep me")},
    };
    bool changed = false;
    const QJsonObject out = SettingsMigration::migrateDocument(stable, &changed);
    QCOMPARE(changed, false);
    QCOMPARE(out, stable);
}

QTEST_GUILESS_MAIN(TestSettingsMigration)

#include "tst_settings_migration.moc"
