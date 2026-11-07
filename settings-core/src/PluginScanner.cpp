#include "PluginScanner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QMetaObject>
#include <QPointer>
#include <QStringList>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <utility>

namespace {

QVariantMap readManifestRow(const QString &dirPath, const QString &manifestPath, bool builtin)
{
    QVariantMap row{
        {QStringLiteral("dir"), dirPath},
        {QStringLiteral("builtin"), builtin},
    };
    auto fail = [&](const QString &detail, const QString &fallback) {
        row.insert(QStringLiteral("error"), detail.isEmpty() ? fallback : detail);
        return row;
    };

    QFile manifest(manifestPath);
    if (!manifest.open(QIODevice::ReadOnly))
        return fail(manifest.errorString(), QStringLiteral("cannot open manifest.json"));

    const QByteArray bytes = manifest.readAll();
    if (manifest.error() != QFileDevice::NoError)
        return fail(manifest.errorString(), QStringLiteral("cannot read manifest.json"));

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return fail(parseError.errorString(), QStringLiteral("manifest is not valid JSON"));
    if (!doc.isObject() && !doc.isArray())
        return fail({}, QStringLiteral("manifest must be a JSON object or array"));

    row.insert(QStringLiteral("manifest"), doc.toVariant());
    return row;
}

QString rowAsJson(const QVariantMap &row)
{
    QJsonObject obj{
        {QStringLiteral("dir"), row.value(QStringLiteral("dir")).toString()},
        {QStringLiteral("builtin"), row.value(QStringLiteral("builtin")).toBool()},
    };
    const auto manifest = row.constFind(QStringLiteral("manifest"));
    if (manifest != row.cend())
        obj.insert(QStringLiteral("manifest"), QJsonValue::fromVariant(manifest.value()));
    else
        obj.insert(QStringLiteral("error"), row.value(QStringLiteral("error")).toString());

    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace

struct PluginScanner::SharedState
{
    // Lives on the scanner's thread; workers hold shared_ptr so queued posts stay valid.
    QObject inbox;
    QPointer<PluginScanner> owner;
    std::atomic<quint64> generation{0};
};

PluginScanner::PluginScanner(QObject *parent)
    : QObject(parent)
    , m_state(std::make_shared<SharedState>())
{
    m_state->owner = this;
}

PluginScanner::~PluginScanner()
{
    m_state->owner = nullptr;
    m_state->generation.fetch_add(1, std::memory_order_acq_rel);
}

void PluginScanner::scan(const QString &userRoot, const QString &builtinRoot)
{
    const auto state = m_state;
    const quint64 generation =
        state->generation.fetch_add(1, std::memory_order_acq_rel) + 1;

    QThreadPool::globalInstance()->start([state, generation, userRoot, builtinRoot]() {
        QStringList payloads;
        try {
            const QVariantList rows = scanRoots(userRoot, builtinRoot);
            payloads.reserve(rows.size());
            for (const QVariant &row : rows)
                payloads.append(rowAsJson(row.toMap()));
        } catch (...) {
        }

        QMetaObject::invokeMethod(
            &state->inbox,
            [state, generation, payloads = std::move(payloads)]() {
                auto liveOwner = [&]() -> PluginScanner * {
                    // Re-check each step: a slot may delete the scanner or start a new scan.
                    if (state->generation.load(std::memory_order_acquire) != generation)
                        return nullptr;
                    return state->owner.data();
                };

                for (const QString &payload : payloads) {
                    PluginScanner *owner = liveOwner();
                    if (!owner)
                        return;
                    emit owner->entry(payload);
                }
                if (PluginScanner *owner = liveOwner())
                    emit owner->finished();
            },
            Qt::QueuedConnection);
    });
}

QVariantList PluginScanner::scanRoots(const QString &userRoot, const QString &builtinRoot)
{
    QVariantList rows = scanRoot(userRoot, false);
    rows.append(scanRoot(builtinRoot, true));
    return rows;
}

QVariantList PluginScanner::scanRoot(const QString &root, bool builtin)
{
    QVariantList rows;
    // QDir("") resolves to cwd; an empty root must produce no entries.
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return rows;

    const QDir dir(root);
    QFileInfoList children = dir.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
        QDir::NoSort);
    std::sort(children.begin(), children.end(),
              [](const QFileInfo &a, const QFileInfo &b) {
                  return a.fileName() < b.fileName();
              });

    for (const QFileInfo &child : children) {
        const QString name = child.fileName();
        if (name.isEmpty() || name.startsWith(QLatin1Char('.'))
            || name == QStringLiteral("node_modules")
            || name == QStringLiteral("builtin")
            || !child.isDir()) {
            continue;
        }

        const QString dirPath = dir.filePath(name);
        const QString manifestPath = dirPath + QStringLiteral("/manifest.json");
        // isFile() follows symlinks; missing or broken manifests are silently skipped.
        if (!QFileInfo(manifestPath).isFile())
            continue;

        rows.append(readManifestRow(dirPath, manifestPath, builtin));
    }

    return rows;
}
