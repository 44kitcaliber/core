#include <QtTest>

#include "SettingsStore.h"

#include "TestSupport.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>

using namespace SettingsCore;

class TestMigration : public QObject
{
    Q_OBJECT

private slots:
    void loadNormalizesV3GlassAndStampsVersion();
    void upgradedFileIsNotRewrittenOnSecondLoad();
    void cleanVersionUpgradeProducesNoDiagnostics();
};

void TestMigration::loadNormalizesV3GlassAndStampsVersion()
{
    StoreFixture fixture;
    QVERIFY(fixture.isValid());
    const QJsonObject raw = {
        {QStringLiteral("_version"), 3},
        {QStringLiteral("glass"),
         QJsonObject{
             {QStringLiteral("style"), QStringLiteral("bogus")},
             {QStringLiteral("opacity"), 7.0},
             {QStringLiteral("blur"), -1.0},
         }},
    };
    QVERIFY(StoreFixture::writeJson(fixture.configPath(), raw));

    SettingsStore store;
    QCOMPARE(store.get(QStringLiteral("glass"), QStringLiteral("style")).toString(),
             QStringLiteral("liquid"));
    QCOMPARE(store.get(QStringLiteral("glass"), QStringLiteral("opacity")).toDouble(),
             1.0);
    QCOMPARE(store.get(QStringLiteral("glass"), QStringLiteral("blur")).toDouble(),
             0.0);

    store.flush();
    const QJsonObject saved = StoreFixture::readJson(fixture.configPath());
    QCOMPARE(saved.value(QStringLiteral("_version")).toInt(), 4);
    QCOMPARE(saved.value(QStringLiteral("glass"))
                 .toObject()
                 .value(QStringLiteral("style"))
                 .toString(),
             QStringLiteral("liquid"));
}

void TestMigration::upgradedFileIsNotRewrittenOnSecondLoad()
{
    StoreFixture fixture;
    QVERIFY(fixture.isValid());
    const QJsonObject raw = {
        {QStringLiteral("_version"), 3},
        {QStringLiteral("bar"), QJsonObject{{QStringLiteral("barHeight"), 30}}},
        {QStringLiteral("glass"), QJsonObject{{QStringLiteral("opacity"), 0.5}}},
    };
    QVERIFY(StoreFixture::writeJson(fixture.configPath(), raw));

    {
        SettingsStore store;
        store.flush();
    }

    QFile file(fixture.configPath());
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray first = file.readAll();
    file.close();
    const QJsonObject rewritten = StoreFixture::readJson(fixture.configPath());
    QCOMPARE(rewritten.value(QStringLiteral("_version")).toInt(), 4);
    const QDateTime firstModified = QFileInfo(fixture.configPath()).lastModified();

    QTest::qWait(1100);

    {
        SettingsStore store;
        store.flush();
    }

    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), first);
    QCOMPARE(QFileInfo(fixture.configPath()).lastModified(), firstModified);
}

void TestMigration::cleanVersionUpgradeProducesNoDiagnostics()
{
    StoreFixture fixture;
    QVERIFY(fixture.isValid());
    const QJsonObject raw = {
        {QStringLiteral("_version"), 3},
        {QStringLiteral("glass"), QJsonObject{{QStringLiteral("enabled"), false}}},
        {QStringLiteral("bar"), QJsonObject{{QStringLiteral("barHeight"), 30}}},
    };
    QVERIFY(StoreFixture::writeJson(fixture.configPath(), raw));

    SettingsStore store;
    QCOMPARE(store.get(QStringLiteral("glass"), QStringLiteral("enabled")).toBool(), false);
    QCOMPARE(store.get(QStringLiteral("bar"), QStringLiteral("barHeight")).toInt(), 30);
    QVERIFY2(store.diagnostics().isEmpty(),
             qPrintable(QStringLiteral("%1 diagnostics recorded")
                            .arg(store.diagnostics().size())));

    store.flush();
    const QJsonObject saved = StoreFixture::readJson(fixture.configPath());
    QCOMPARE(saved.value(QStringLiteral("_version")).toInt(), 4);
}

QTEST_GUILESS_MAIN(TestMigration)

#include "tst_migration.moc"
