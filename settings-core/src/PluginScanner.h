#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

// LerpPlugins.PluginScanner: native plugin discovery for the shell.
//
// One level below each root, every non-hidden folder that is not `node_modules`
// or `builtin` and that contains `manifest.json` produces one row. Rows are
// either the parsed manifest or a read/parse error. The scanner does not
// validate, deduplicate or enable anything; that is the plugin host's job.
class PluginScanner : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit PluginScanner(QObject *parent = nullptr);
    ~PluginScanner() override;

    // Starts an asynchronous scan. The walk and file reads run on a worker;
    // rows are delivered through `entry` on this object's thread, followed by
    // one `finished`. A newer call supersedes an older one.
    Q_INVOKABLE void scan(const QString &userRoot, const QString &builtinRoot);

    // Synchronous helpers. They are pure, thread-safe and emit nothing.
    static QVariantList scanRoots(const QString &userRoot, const QString &builtinRoot);
    static QVariantList scanRoot(const QString &root, bool builtin);

signals:
    void entry(const QString &json);
    void finished();

private:
    struct SharedState;

    std::shared_ptr<SharedState> m_state;
};
